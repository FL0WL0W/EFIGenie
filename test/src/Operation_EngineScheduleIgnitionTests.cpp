#include "Operations/Binding.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "Operations/Operation_EngineScheduleIgnition.h"
#include "MockTimerService.h"
using namespace testing;

using namespace EmbeddedIOServices;
using namespace OperationArchitecture;
using namespace EFIGenie;

namespace UnitTests
{
	class Operation_EngineScheduleIgnitionTests : public ::testing::Test
	{
	protected:
        struct Timer : MockTimerService
        {
            size_t Pending() { ReturnCallBack(); return PendingTaskCount(); }
        } _timerService;
        inline static ITimerService *timerService;
        inline static Interpreter interpreter;
        static constexpr Interpreter *owner = &interpreter;
        using Scheduler = Operation_EngineScheduleIgnition<timerService, owner>;
        static constexpr auto schedulerEntry = Bind<Scheduler>(40006);
        static_assert(schedulerEntry.PayloadSize == 4);
        struct
        {
            Operation_EngineScheduleIgnitionConfig<&interpreter> config;
            float angle;
            Instruction output;
        } image{{1}, 0, {0, 4}};
        struct
        {
            Operation_EngineScheduleIgnitionConfig<&interpreter> config;
            float angles[4];
            Instruction output;
        } shared{{4}, {60, 240, 420, 600}, {0, 4}};
        struct Output
        {
            inline static bool high;
            void Execute(bool value) { high = value; }
        };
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

		Operation_EngineScheduleIgnitionTests()
		{
            timerService = &_timerService;
            Root root{{0, 1}};
            EXPECT_TRUE(interpreter.Load(&image.output, sizeof(image.output), {&entry.Id, 1}, &entry, 1, &root, 1));

			EXPECT_CALL(_timerService, GetTicksPerSecond()).WillRepeatedly(Return(5000));
			_operation = static_cast<Scheduler *>(schedulerEntry.Create(arena, &image.config));
			_operation->Initialize();
		}

		~Operation_EngineScheduleIgnitionTests()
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

	// Not synced, not dwelling
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenNotSynced_ThenNoTasksScheduled)
	{
		_enginePosition.Synced = false;

		auto result = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_EQ(std::get<1>(result), 0);
	}

	// Not enabled, not dwelling
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenNotEnabled_ThenNoTasksScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);

		auto result = _operation->Schedule(_enginePosition, false, 0.003f, 10, 0.0005f);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_EQ(std::get<1>(result), 0);
	}

	// Normal operation - first dwell (not dwelling)
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenFirstIgnition_ThenDwellAndIgniteScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		tick_t dwellAt = std::get<0>(result);
		tick_t igniteAt = std::get<1>(result);
		ASSERT_GT(dwellAt, 0);
		ASSERT_GT(igniteAt, dwellAt);
		ASSERT_EQ(igniteAt - dwellAt, 15); // 0.003s * 5000 ticks/s = 15 ticks
	}

	// Already dwelling, schedule ignite and next dwell
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenAlreadyDwelling_ThenIgniteAndNextDwellScheduled)
	{
		SetupSyncedPosition(1000, 90, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());

		// First schedule dwelling
		auto result1 = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		// Simulate dwell task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result1)));
		_timerService.ReturnCallBackPrivateFunction();

		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result1) + 1));
		auto result2 = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		// Simulate ignite task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<1>(result2)));
		_timerService.ReturnCallBackPrivateFunction();

		//both calculate ignite the same
		ASSERT_EQ(std::get<1>(result1), std::get<1>(result2));
		//dwell is next dwell and ignite is before next dwell
		ASSERT_GT(std::get<0>(result2), std::get<1>(result2));
	}

	// Dwell time variation
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenDifferentDwellTimes_ThenTimingAdjusted)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result1 = _operation->Schedule(_enginePosition, true, 0.002f, 10, 0.0005f);
		tick_t span1 = std::get<1>(result1) - std::get<0>(result1);

		// Reset operation
		Destroy();
		_operation = static_cast<Scheduler *>(schedulerEntry.Create(arena, &image.config));
		_operation->Initialize();

		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result2 = _operation->Schedule(_enginePosition, true, 0.004f, 10, 0.0005f);
		tick_t span2 = std::get<1>(result2) - std::get<0>(result2);

		ASSERT_NE(span1, span2);
		ASSERT_EQ(span1, 10); // 0.002s * 5000
		ASSERT_EQ(span2, 20); // 0.004s * 5000
	}

	// Ignition advance affects timing
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenDifferentAdvance_ThenTimingShifted)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result1 = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);
		tick_t igniteAt1 = std::get<1>(result1);

		// Reset operation
		Destroy();
		_operation = static_cast<Scheduler *>(schedulerEntry.Create(arena, &image.config));
		_operation->Initialize();

		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result2 = _operation->Schedule(_enginePosition, true, 0.003f, 20, 0.0005f);
		tick_t igniteAt2 = std::get<1>(result2);

		ASSERT_NE(igniteAt1, igniteAt2);
	}

	TEST_F(Operation_EngineScheduleIgnitionTests, ReadsTDCFromTheBoundConfig)
	{
		SetupSyncedPosition(1000, 0, 5000, false); // One timer tick per degree.
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		image.angle = 45;
		const auto first = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);
		image.angle = 90;
		const auto second = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		EXPECT_EQ(std::get<0>(first) + 45, std::get<0>(second));
		EXPECT_EQ(std::get<1>(first) + 45, std::get<1>(second));
	}

	// Not synced but dwelling - schedules ignite
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenNotSyncedButDwelling_ThenIgniteScheduled)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));
		EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());

		// First schedule dwelling
		auto result = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		// Simulate dwell task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<0>(result)));
		_timerService.ReturnCallBackPrivateFunction();

		// Now lose sync
		_enginePosition.Synced = false;

		//schedule ignition
		result = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);

		ASSERT_EQ(std::get<0>(result), 0);
		ASSERT_GT(std::get<1>(result), 0); // Ignite tick is non-zero

		// Simulate ignite task firing
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(std::get<1>(result)));
		_timerService.ReturnCallBackPrivateFunction();
	}

	// Very short dwell time rounds up to at least 1 tick
	TEST_F(Operation_EngineScheduleIgnitionTests, WhenVeryShortDwell_ThenScheduledCorrectly)
	{
		SetupSyncedPosition(1000, 0, 3600, false);
		EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(1000));

		auto result = _operation->Schedule(_enginePosition, true, 0.00009f, 10, 0.0005f); // 0.09ms = 0.45 ticks

		tick_t dwellAt = std::get<0>(result);
		tick_t igniteAt = std::get<1>(result);
		ASSERT_GT(igniteAt, dwellAt);
		ASSERT_EQ(igniteAt - dwellAt, 1); // at least 1 tick
	}
    TEST_F(Operation_EngineScheduleIgnitionTests, SharedCoilUsesOneTaskPairAndFoldsCrankAngles)
    {
        Destroy();
        interpreter.Clear();
        Root root{{0, 1}};
        ASSERT_TRUE(interpreter.Load(&shared.output, sizeof(shared.output), {&entry.Id, 1}, &entry, 1, &root, 1));
        _operation = static_cast<Scheduler *>(schedulerEntry.Create(arena, &shared.config));
        ASSERT_TRUE(_operation->Initialize());
        tick_t now = 0xfffffff0;
        EXPECT_CALL(_timerService, GetTick()).WillRepeatedly([&] { return now; });
        EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());
        const auto origin = now;
        SetupSyncedPosition(now, 0, 5000, true);
        const auto run = [&] { return _operation->Schedule(_enginePosition, true, .003f, 0.f, .0005f); };
        Output::high = false;
        const auto first = run();
        EXPECT_EQ(std::get<0>(first), origin + 45);
        EXPECT_EQ(std::get<1>(first), origin + 60);
        now = origin + 45;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_TRUE(Output::high);
        EXPECT_EQ(std::get<1>(run()), origin + 60);
        now = origin + 60;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_FALSE(Output::high);
        _enginePosition.Sequential = false;
        EXPECT_EQ(std::get<1>(run()), origin + 240);
        now = origin + 225;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_TRUE(Output::high);
        _enginePosition.Synced = false;
        run();
        now = origin + 240;
        _timerService.ReturnCallBackPrivateFunction();
        EXPECT_FALSE(Output::high);
        EXPECT_EQ(_timerService.Pending(), 0u);
        EXPECT_CALL(_timerService, GetTick()).WillRepeatedly(Return(now));
    }


    TEST_F(Operation_EngineScheduleIgnitionTests, ReportsExecutedEdgesOnlyAfterThePulseFinishes)
    {
        SetupSyncedPosition(1000, 90, 3600, false);
        tick_t now = 1000;
        EXPECT_CALL(_timerService, GetTick()).WillRepeatedly([&] { return now; });
        EXPECT_CALL(_timerService, ScheduleCallBack(_)).WillRepeatedly(Return());
        const auto run = [&](bool enable) { return _operation->Execute(_enginePosition, enable, 0.003f, 10, 0.0005f); };
        const auto none = std::make_tuple(0u, 0u);
        EXPECT_EQ(run(true), none);
        const auto [on, off] = _operation->Schedule(_enginePosition, true, 0.003f, 10, 0.0005f);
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
