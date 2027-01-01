#include "Operations/Binding.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "Operations/Operation_EngineScheduleInjection.h"
#include "MockTimerService.h"
using namespace testing;

using namespace EmbeddedIOServices;
using namespace OperationArchitecture;
using namespace EFIGenie;

namespace UnitTests
{
	class Operation_EngineScheduleInjectionTests : public ::testing::Test
	{
	protected:
        struct Timer : MockTimerService
        {
            size_t Pending() { ReturnCallBack(); return PendingTaskCount(); }
        } _timerService;
        inline static ITimerService *timerService;
        inline static Interpreter interpreter;
        static constexpr Interpreter *owner = &interpreter;
        using Scheduler = Operation_EngineScheduleInjection<timerService, owner>;
        static constexpr auto schedulerEntry = Bind<Scheduler>(40007);
        static_assert(schedulerEntry.PayloadSize == 8);
        struct
        {
            Operation_EngineScheduleInjectionConfig<&interpreter> config;
            Instruction output;
        } image{{0, Middle}, {0, 4}};
        struct Output { void Execute(bool) {} };
        static constexpr auto entry = Bind<Output>(1);

        void Destroy()
        {
            // Run the queued cancellations as the mock timer is kicked.
            EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly([this](tick_t tick) {
                if (tick == _timerService.GetTick()) _timerService.ReturnCallBackPrivateFunction();
            });
            schedulerEntry.Destroy(_operation);
            arena = StateArena(storage, sizeof(storage));
            testing::Mock::VerifyAndClearExpectations(&_timerService);
            EXPECT_CALL(_timerService, GetTicksPerSecond()).WillRepeatedly(Return(5000));
        }

		alignas(Scheduler) uint8_t storage[sizeof(Scheduler)];
		StateArena arena{storage, sizeof(storage)};
		Scheduler *_operation;
		EnginePosition _enginePosition;

		Operation_EngineScheduleInjectionTests()
		{
            timerService = &_timerService;
            Root root{{0, 1}};
            EXPECT_TRUE(interpreter.Load(&image.output, sizeof(image.output), {&entry.Id, 1}, &entry, 1, &root, 1));

			EXPECT_CALL(_timerService, GetTicksPerSecond()).WillRepeatedly(Return(5000));
			_operation = static_cast<Scheduler *>(schedulerEntry.Create(arena, &image.config));
			_operation->Initialize();
		}

		~Operation_EngineScheduleInjectionTests()
		{
			Destroy();
			interpreter.Clear();
		}

		void SetupSyncedPosition(tick_t calculatedTick, float position, float positionDot, bool sequential)
		{
			_enginePosition.CalculatedTick = calculatedTick;
			_enginePosition.Position = position;
			_enginePosition.PositionDot = positionDot;
			_enginePosition.Sequential = sequential;
			_enginePosition.Synced = true;
		}
	};

	// Not synced, don't open
	TEST_F(Operation_EngineScheduleInjectionTests, WhenNotSynced_ThenNoTasksScheduled)
	{
		_enginePosition.Synced = false;

		auto result = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_EQ(std::get<1>(result), 0);
	}

	// Not enabled, don't open
	TEST_F(Operation_EngineScheduleInjectionTests, WhenNotEnabled_ThenNoTasksScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);

		auto result = _operation->Schedule(_enginePosition, false, 0.01f, 0);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_EQ(std::get<1>(result), 0);
	}

	// Normal operation - first injection (not open)
	TEST_F(Operation_EngineScheduleInjectionTests, WhenFirstInjection_ThenOpenAndCloseScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false); // 360deg at 3600deg/s = 0.1s per cycle
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		auto result = _operation->Schedule(_enginePosition, true, 0.01f, 0); // 10ms pulse width

		tick_t openAt = std::get<0>(result);
		tick_t closeAt = std::get<1>(result);
		ASSERT_GT(openAt, 0);
		ASSERT_GT(closeAt, openAt);
		ASSERT_EQ(closeAt - openAt, 50); // 0.01s * 5000 ticks/s = 50 ticks

		// Verify tasks are scheduled in the task list
		const auto pending = _timerService.Pending();
		ASSERT_EQ(pending, 2); // open and close tasks
	}

	// 100% duty cycle
	TEST_F(Operation_EngineScheduleInjectionTests, When100PercentDutyCycle_ThenInjectorStaysOpen)
	{
		SetupSyncedPosition(1000, 0, 3600, false); // ticksPerCycle = 500
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		auto result = _operation->Schedule(_enginePosition, true, 0.1f, 0); // 100ms = 500 ticks >= ticksPerCycle

		tick_t openAt = std::get<0>(result);
		tick_t closeAt = std::get<1>(result);
		ASSERT_GT(openAt, 0);
		ASSERT_EQ(closeAt, 0); // No close scheduled

		// Verify only open task is scheduled
		const auto pending = _timerService.Pending();
		ASSERT_EQ(pending, 1); // only open task
	}

	// Injector already open, schedule close and next open
	TEST_F(Operation_EngineScheduleInjectionTests, WhenAlreadyOpen_ThenCloseAndNextOpenScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());

		// First schedule open
		auto result1 = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		// Simulate open task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result1)));
		_timerService.ReturnCallBackPrivateFunction();

		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result1) + 1));
		auto result2 = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		// Simulate close task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<1>(result2)));
		_timerService.ReturnCallBackPrivateFunction();

		//both calculate close the same
		ASSERT_EQ(std::get<1>(result1), std::get<1>(result2));
		//open is next open and close is before next open
		ASSERT_GT(std::get<0>(result2), std::get<1>(result2));
	}

	// Injector position offset
	TEST_F(Operation_EngineScheduleInjectionTests, WhenInjectionPositionOffset_ThenTimingShifted)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		auto result1 = _operation->Schedule(_enginePosition, true, 0.01f, 0);
		tick_t openAt1 = std::get<0>(result1);

		// Try with different injection position
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		auto result2 = _operation->Schedule(_enginePosition, true, 0.01f, 90); // 90 degree offset
		tick_t openAt2 = std::get<0>(result2);

		ASSERT_NE(openAt1, openAt2);
	}

	// Test 11: Not synced but injector open - schedules close
	TEST_F(Operation_EngineScheduleInjectionTests, WhenNotSyncedButOpen_ThenCloseScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());

		// First schedule open
		auto result = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		// Simulate open task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result)));
		_timerService.ReturnCallBackPrivateFunction();

		// Now lose sync
		_enginePosition.Synced = false;

		//schedule close
		result = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_GT(std::get<1>(result), 0); // Close tick is non-zero

		// Simulate close task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<1>(result)));
		_timerService.ReturnCallBackPrivateFunction();
	}

	// Test 12: Very short pulse width
	TEST_F(Operation_EngineScheduleInjectionTests, WhenVeryShortPulse_ThenScheduledCorrectly)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		auto result = _operation->Schedule(_enginePosition, true, 0.00009f, 0); // 0.09ms = 0.45 ticks

		tick_t openAt = std::get<0>(result);
		tick_t closeAt = std::get<1>(result);
		ASSERT_GT(closeAt, openAt);
		ASSERT_EQ(closeAt - openAt, 1); // at least 1 tick
	}

	TEST_F(Operation_EngineScheduleInjectionTests, ReadsTDCAndInjectAtFromTheBoundConfig)
	{
		SetupSyncedPosition(1000, 0, 5000, false); // One timer tick per degree.
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).Times(AtLeast(1));

		image.config.TDC = 45;
		const auto first = _operation->Schedule(_enginePosition, true, 0.01f, 0);
		image.config.TDC = 90;
		const auto second = _operation->Schedule(_enginePosition, true, 0.01f, 0);

		EXPECT_EQ(std::get<0>(first) + 45, std::get<0>(second));
		EXPECT_EQ(std::get<1>(first) + 45, std::get<1>(second));

		// Moving the reference from the middle to the end advances the 50-tick pulse by 25 ticks.
		image.config.InjectAt = End;
		const auto end = _operation->Schedule(_enginePosition, true, 0.01f, 0);
		EXPECT_EQ(std::get<0>(second) - 25, std::get<0>(end));
		EXPECT_EQ(std::get<1>(second) - 25, std::get<1>(end));
	}

    TEST_F(Operation_EngineScheduleInjectionTests, ReportsExecutedEdgesOnlyAfterThePulseFinishes)
    {
        SetupSyncedPosition(1000, 90, 3600, false);
        tick_t now = 1000;
        EXPECT_CALL(_timerService, GetTick()).WillRepeatedly([&] { return now; });
        EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());
        const auto run = [&](bool enable) { return _operation->Execute(_enginePosition, enable, 0.01f, 0); };
        const auto none = std::make_tuple(0u, 0u);
        EXPECT_EQ(run(true), none);
        const auto [on, off] = _operation->Schedule(_enginePosition, true, 0.01f, 0);
        now = on + 1;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_EQ(run(false), none);
        now = off + 2;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_EQ(run(false), std::make_tuple(on + 1, off + 2));
        EXPECT_EQ(run(false), std::make_tuple(on + 1, off + 2));
        EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(now));
    }
}
