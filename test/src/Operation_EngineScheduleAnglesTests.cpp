#include "Operations/EFIGenieOperationRegistry.h"
#include "gtest/gtest.h"
#include <array>
#include <limits>
#include <vector>

namespace
{
    using namespace EmbeddedIOServices;
    using namespace OperationArchitecture;
    using namespace EFIGenie;

    class AngleTimer : public ITimerService
    {
        bool _inInterrupt = false;

        void ScheduleCallBack(tick_t tick) override
        {
            if (!_inInterrupt && tick == Now)
            {
                ++Wakeups;
                Advance(Now);
            }
        }

    public:
        tick_t Now = 0;
        unsigned Wakeups = 0;
        tick_t GetTick() override { return Now; }
        tick_t GetTicksPerSecond() override { return 10000; }
        size_t Pending() const { return PendingTaskCount(); }

        void Advance(tick_t tick)
        {
            Now = tick;
            _inInterrupt = true;
            ReturnCallBack();
            _inInterrupt = false;
        }
    } timer;

    Interpreter interpreter;
    constexpr ITimerService *clockService = &timer;
    using Services = EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter, clockService>;
    std::vector<tick_t> samples;
    struct Sample
    {
        static inline unsigned initialized;
        void Initialize() { ++initialized; }
        void Execute() { samples.push_back(timer.Now); }
    };
    struct WithInput { void Execute(float) {} };
    constexpr auto entries = CombineOperations(MakeOperations(Bind<Sample>(1), Bind<WithInput>(2)),
        EFIGenieOperationRegistry<Services>::Operations());
    constexpr uint32_t ids[] = {1, 2, 40013};

    template<size_t N>
    struct Tune
    {
        Instruction scheduler{2, sizeof(Tune)};
        Operation_EngineScheduleAnglesConfig<&interpreter> config;
        std::array<float, N> angles;
        Instruction child{0, sizeof(Instruction)};

        constexpr Tune(std::array<float, N> list, float deviation = 0) :
            config{deviation, N}, angles(list) { }
    };

    struct SamplingTune
    {
        Instruction scheduler{2, sizeof(SamplingTune)};
        Operation_EngineScheduleAnglesConfig<&interpreter> config{0, 0x80000001u};
        float maxInterval = 1.f;
        float angle = 90.f;
        Instruction child{0, sizeof(Instruction)};
    };

    class EngineScheduleAngles : public testing::Test
    {
    protected:
        Root root{{0, 3}};
        float offset = 0;
        float delay = 0;

        void SetUp() override
        {
            timer.Now = 0;
            timer.Wakeups = 0;
            samples.clear();
            Sample::initialized = 0;
        }

        void TearDown() override
        {
            interpreter.Clear();
            EXPECT_EQ(timer.Pending(), 0u);
        }

        template<class T>
        bool Load(const T &tune)
        {
            return interpreter.Load(&tune, sizeof(tune), {ids, 3}, entries.data(), entries.size(), &root, 1);
        }

        void Position(tick_t tick, float angle, float speed = 10000, bool sequential = true, bool synced = true)
        {
            timer.Now = tick;
            Publish(tick, angle, speed, sequential, synced);
        }

        void Publish(tick_t tick, float angle, float speed = 10000, bool sequential = true, bool synced = true)
        {
            EnginePosition position;
            position.Synced = synced;
            position.Sequential = sequential;
            position.CalculatedTick = tick;
            position.Position = angle;
            position.PositionDot = speed;
            Operation<&interpreter>{root.Address}.Execute(position, offset, delay);
        }
    };

    TEST_F(EngineScheduleAngles, RunsUnsortedAnglesAcrossWrapWithoutAnotherLoopPass)
    {
        static constexpr Tune<4> tune{{5, -10, 0, 360}};
        ASSERT_TRUE(Load(tune));
        Position(100, 700);
        EXPECT_EQ(timer.Pending(), 1u);
        for (auto tick : {109, 110, 120, 125, 480, 840}) timer.Advance(tick);
        EXPECT_EQ(samples, (std::vector<tick_t>{110, 120, 125, 480}));
        EXPECT_EQ(timer.Pending(), 0u);
    }

    TEST_F(EngineScheduleAngles, DelayIsInSecondsAndDoesNotMoveAfterCrossing)
    {
        static constexpr Tune<2> tune{{0, 20}};
        delay = .003f;
        ASSERT_TRUE(Load(tune));
        Position(100, 710);
        Position(115, 5, 5000);
        timer.Advance(139);
        EXPECT_TRUE(samples.empty());
        timer.Advance(140);
        timer.Advance(174);
        timer.Advance(175);
        EXPECT_EQ(samples, (std::vector<tick_t>{140, 175}));
    }

    TEST_F(EngineScheduleAngles, ReschedulesOnSpeedChangeAndFiresOncePerCycle)
    {
        static constexpr Tune<1> tune{{90}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        Position(140, 40, 20000);
        timer.Advance(165);
        Position(165, 90, 20000);
        Position(165, 90, 20000);
        timer.Advance(190);
        Position(490, 20, 20000);
        timer.Advance(525);
        EXPECT_EQ(samples, (std::vector<tick_t>{165, 525}));
    }

    TEST_F(EngineScheduleAngles, ToleranceUsesTheArmedDeadlineAndSkipsTimerWakeups)
    {
        static constexpr Tune<1> tune{{90}, 2.f};
        delay = .003f;
        ASSERT_TRUE(Load(tune));
        Position(100, 0); // 190 + 30 ticks
        Position(110, 11);
        Position(120, 22); // exactly two degrees from the original prediction
        EXPECT_EQ(timer.Wakeups, 1u);
        Position(130, 33); // drift now exceeds two degrees
        EXPECT_EQ(timer.Wakeups, 2u);
        Position(140, 41); // two degrees in the opposite direction
        EXPECT_EQ(timer.Wakeups, 2u);
        timer.Advance(216);
        EXPECT_TRUE(samples.empty());
        timer.Advance(217);
        timer.Advance(220);
        EXPECT_EQ(samples, (std::vector<tick_t>{217}));
    }

    TEST_F(EngineScheduleAngles, ToleranceScalesWithSpeedAndAppliesIndependentlyToEachAngle)
    {
        static constexpr Tune<2> tune{{30, 90}, 2.f};
        ASSERT_TRUE(Load(tune));
        Position(100, 0); // deadlines at 130 and 190
        Position(120, 27, 5000); // predicted 126 and 246, two ticks per degree
        timer.Advance(126);
        EXPECT_TRUE(samples.empty());
        timer.Advance(130);
        timer.Advance(190);
        timer.Advance(246);
        EXPECT_EQ(samples, (std::vector<tick_t>{130, 246}));
    }

    TEST_F(EngineScheduleAngles, FractionalToleranceAcrossTimerRollover)
    {
        static constexpr Tune<1> tune{{10}, .5f};
        ASSERT_TRUE(Load(tune));
        Position(UINT32_MAX - 19, 0, 5000); // deadline at tick zero
        Position(UINT32_MAX - 9, 5.5f, 5000);
        EXPECT_EQ(timer.Wakeups, 1u);
        Position(UINT32_MAX - 7, 7, 5000);
        EXPECT_EQ(timer.Wakeups, 2u);
        timer.Advance(UINT32_MAX - 1);
        timer.Advance(0);
        EXPECT_EQ(samples, (std::vector<tick_t>{UINT32_MAX - 1}));
    }

    TEST_F(EngineScheduleAngles, JitterAcrossZeroDoesNotRepeatOrPullOtherAnglesForward)
    {
        static constexpr Tune<2> tune{{0, 90}, 1.f};
        ASSERT_TRUE(Load(tune));
        Position(100, 719);
        timer.Advance(101);
        Position(102, 1);
        Position(103, 719);
        Position(104, 0);
        Position(105, 1);
        timer.Advance(194);
        timer.Advance(824);
        EXPECT_EQ(samples, (std::vector<tick_t>{101, 194, 824}));
    }

    TEST_F(EngineScheduleAngles, DecelerationDoesNotPullADistantAngleIntoThePreviousCycle)
    {
        static constexpr Tune<1> tune{{700}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        Position(120, 20, 2500);
        timer.Advance(800);
        EXPECT_TRUE(samples.empty());
        timer.Advance(2840);
        EXPECT_EQ(samples, (std::vector<tick_t>{2840}));
    }

    TEST_F(EngineScheduleAngles, LateFirstReadingSkipsMissedAnglesAndUsesCaptureTime)
    {
        static constexpr Tune<2> tune{{10, 50}};
        ASSERT_TRUE(Load(tune));
        timer.Now = 120;
        Publish(100, 0);
        timer.Advance(150);
        timer.Advance(830);
        EXPECT_EQ(samples, (std::vector<tick_t>{150, 830}));
    }

    TEST_F(EngineScheduleAngles, FrequentReadingsDoNotRepeatAnAngle)
    {
        static constexpr Tune<3> tune{{0, 90, 705}};
        ASSERT_TRUE(Load(tune));
        for (tick_t tick = 0; tick < 1440; ++tick)
        {
            timer.Advance(tick);
            if (tick % 5 == 0) Position(tick, tick % 720);
        }
        EXPECT_EQ(samples, (std::vector<tick_t>{0, 90, 705, 720, 810, 1425}));
    }

    TEST_F(EngineScheduleAngles, CrossingDuringAccelerationKeepsItsDelay)
    {
        static constexpr Tune<1> tune{{90}};
        delay = .003f;
        ASSERT_TRUE(Load(tune));
        Position(100, 80);
        Position(107, 94, 20000);
        timer.Advance(134);
        EXPECT_TRUE(samples.empty());
        timer.Advance(135);
        EXPECT_EQ(samples, (std::vector<tick_t>{135}));
    }

    TEST_F(EngineScheduleAngles, CrankOnlyCoalescesEquivalentAnglesAndSequentialRestoresThem)
    {
        static constexpr Tune<2> tune{{370, 10}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0, 10000, false);
        timer.Advance(110);
        Position(120, 20, 10000, false);
        timer.Advance(470);
        Position(480, 20);
        timer.Advance(830);
        timer.Advance(1190);
        EXPECT_EQ(samples, (std::vector<tick_t>{110, 470, 830, 1190}));
    }

    TEST_F(EngineScheduleAngles, SwitchingCycleLengthAtTheFiringAngleDoesNotFireAgain)
    {
        static constexpr Tune<1> tune{{90}, 1.f};
        ASSERT_TRUE(Load(tune));
        Position(100, 80, 10000, false);
        timer.Advance(110);
        Position(110, 90, 10000, true);
        Position(111, 89, 10000, false);
        timer.Advance(112);
        timer.Advance(472);
        EXPECT_EQ(samples, (std::vector<tick_t>{110, 472}));
    }

    TEST_F(EngineScheduleAngles, FoldedAnglesShareFiringHistoryWhenTheCycleChanges)
    {
        static constexpr Tune<2> tune{{10, 370}};
        ASSERT_TRUE(Load(tune));
        Position(100, 360);
        timer.Advance(110);
        Position(110, 10, 10000, false);
        Position(111, 369);
        timer.Advance(112);
        timer.Advance(472);
        EXPECT_EQ(samples, (std::vector<tick_t>{110, 472}));
    }

    TEST_F(EngineScheduleAngles, CancelsOnLostSyncOrStoppedEngineAndClearsPendingWork)
    {
        static constexpr Tune<1> tune{{90}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        Position(120, 20, 10000, true, false);
        EXPECT_EQ(timer.Pending(), 0u);
        Position(200, 0);
        Position(220, 20, 0);
        EXPECT_EQ(timer.Pending(), 0u);
        Position(300, 0);
        interpreter.Clear();
        timer.Advance(390);
        EXPECT_TRUE(samples.empty());
    }

    TEST_F(EngineScheduleAngles, SupportsMoreAnglesThanTimerQueueSlotsAndTickRollover)
    {
        static constexpr Tune<10> tune{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}};
        ASSERT_TRUE(Load(tune));
        Position(UINT32_MAX - 4, 0);
        for (tick_t i = 1; i < 10; ++i) timer.Advance(UINT32_MAX - 4 + i);
        ASSERT_EQ(samples.size(), 10u);
        for (tick_t i = 0; i < 10; ++i) EXPECT_EQ(samples[i], UINT32_MAX - 4 + i);
    }

    TEST_F(EngineScheduleAngles, OffsetsChangeWithTheSamePositionReading)
    {
        static constexpr Tune<1> tune{{90}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        offset = 20;
        Position(100, 0);
        delay = .001f;
        Position(100, 0);
        timer.Advance(219);
        EXPECT_TRUE(samples.empty());
        timer.Advance(220);
        EXPECT_EQ(samples, (std::vector<tick_t>{220}));
    }

    TEST_F(EngineScheduleAngles, NegativeOffsetWrapsWithCrankOnlyAndCoalescesEquivalentAngles)
    {
        static constexpr Tune<2> tune{{0, 360}};
        ASSERT_TRUE(Load(tune));
        offset = -370;
        Position(100, 330, 10000, false);
        timer.Advance(119);
        EXPECT_TRUE(samples.empty());
        timer.Advance(120);
        EXPECT_EQ(samples, (std::vector<tick_t>{120}));
    }

    TEST_F(EngineScheduleAngles, DelayChangeAffectsOnlyFutureCrossings)
    {
        static constexpr Tune<2> tune{{10, 40}, 2.f};
        ASSERT_TRUE(Load(tune));
        delay = .003f;
        Position(100, 0);
        delay = .001f;
        Position(115, 15);
        delay = .0009f; // less than angular tolerance, but changes the delay
        Position(125, 25);
        timer.Advance(139);
        EXPECT_TRUE(samples.empty());
        timer.Advance(140);
        timer.Advance(149);
        EXPECT_EQ(samples, (std::vector<tick_t>{140, 149}));
    }

    TEST_F(EngineScheduleAngles, LongerDelayCannotReplayACrossingThatAlreadyFired)
    {
        static constexpr Tune<1> tune{{10}};
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        timer.Advance(110);
        delay = .020f;
        Position(110, 10);
        timer.Advance(310);
        EXPECT_EQ(samples, (std::vector<tick_t>{110}));
        timer.Advance(1030);
        EXPECT_EQ(samples, (std::vector<tick_t>{110, 1030}));
    }

    TEST_F(EngineScheduleAngles, PositiveOffsetAndDelayWrapAcrossCycleAndTimer)
    {
        static constexpr Tune<1> tune{{715}};
        ASSERT_TRUE(Load(tune));
        offset = 10;
        delay = .001f;
        Position(UINT32_MAX - 19, 710);
        timer.Advance(4);
        EXPECT_TRUE(samples.empty());
        timer.Advance(5);
        EXPECT_EQ(samples, (std::vector<tick_t>{5}));
    }

    TEST_F(EngineScheduleAngles, InvalidOffsetsCancelAndAValidReadingCanRearm)
    {
        static constexpr Tune<1> tune{{90}};
        ASSERT_TRUE(Load(tune));
        for (float invalid : {-0.001f, 200000.f, std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::quiet_NaN()})
        {
            delay = 0;
            Position(100, 0);
            ASSERT_EQ(timer.Pending(), 1u);
            delay = invalid;
            Position(100, 0);
            EXPECT_EQ(timer.Pending(), 0u);
        }
        delay = 0;
        Position(100, 0);
        offset = std::numeric_limits<float>::infinity();
        Position(100, 0);
        EXPECT_EQ(timer.Pending(), 0u);
        offset = 5.f;
        Position(100, 0);
        timer.Advance(195);
        EXPECT_EQ(samples, (std::vector<tick_t>{195}));
    }

    TEST_F(EngineScheduleAngles, SamplesAtRestAndStopsOnClear)
    {
        const SamplingTune tune;
        ASSERT_TRUE(Load(tune));
        EXPECT_TRUE(samples.empty());
        Position(10, 0, 0, false, false);
        Position(5000, 0, 0, false, false);
        timer.Advance(10009);
        EXPECT_EQ(samples, (std::vector<tick_t>{10}));
        timer.Advance(10010);
        timer.Advance(20010);
        interpreter.Clear();
        timer.Advance(30010);
        EXPECT_EQ(samples, (std::vector<tick_t>{10, 10010, 20010}));
    }

    TEST_F(EngineScheduleAngles, LastActualSampleSetsTimeoutAcrossSyncLossAndWrap)
    {
        const SamplingTune tune;
        ASSERT_TRUE(Load(tune));
        Position(UINT32_MAX - 100, 0);
        timer.Advance(UINT32_MAX - 10);
        Position(10, 0, 0, false, false);
        timer.Advance(9988);
        EXPECT_EQ(samples.size(), 1u);
        timer.Advance(9989);
        Position(10000, 0);
        timer.Advance(10090);
        timer.Advance(19989);
        EXPECT_EQ(samples, (std::vector<tick_t>{UINT32_MAX - 10, 9989, 10090}));
    }

    TEST_F(EngineScheduleAngles, TimeoutPreservesDelayedAngleAndTiesSampleOnce)
    {
        SamplingTune tune;
        tune.maxInterval = .01f;
        delay = .011f;
        ASSERT_TRUE(Load(tune));
        Position(100, 0);
        timer.Advance(200);
        timer.Advance(300);
        timer.Advance(400);
        EXPECT_EQ(samples, (std::vector<tick_t>{200, 300, 400}));
    }

    TEST_F(EngineScheduleAngles, ValidatesOptionalIntervalAndZeroDisablesIt)
    {
        SamplingTune tune;
        for (float invalid : {-1.f, .000001f, 300000.f, std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::quiet_NaN()})
        {
            tune.maxInterval = invalid;
            EXPECT_FALSE(Load(tune));
        }
        tune.maxInterval = 0;
        ASSERT_TRUE(Load(tune));
        Position(100, 0, 0, false, false);
        timer.Advance(20100);
        EXPECT_TRUE(samples.empty());
        Position(20200, 0);
        timer.Advance(20290);
        EXPECT_EQ(samples, (std::vector<tick_t>{20290}));
        EXPECT_EQ(timer.Pending(), 0u);
    }

    TEST_F(EngineScheduleAngles, RejectsInvalidTuneAndChildSignature)
    {
        Tune<1> tune{{90}};
        static_assert(sizeof(tune.config) == 8);
        root.Signature = {0, 1};
        EXPECT_FALSE(Load(tune));
        root.Signature = {0, 3};
        tune.config.CountAndFlags = 0;
        EXPECT_FALSE(Load(tune));
        tune.config.CountAndFlags = 2;
        EXPECT_FALSE(Load(tune));
        tune.config.CountAndFlags = 0x40000001u;
        EXPECT_FALSE(Load(tune));
        tune.config.CountAndFlags = UINT32_MAX;
        EXPECT_FALSE(Load(tune));
        tune.config.CountAndFlags = 1;
        tune.config.AngularDeviation = -1;
        EXPECT_FALSE(Load(tune));
        tune.config.AngularDeviation = std::numeric_limits<float>::quiet_NaN();
        EXPECT_FALSE(Load(tune));
        tune.config.AngularDeviation = std::numeric_limits<float>::infinity();
        EXPECT_FALSE(Load(tune));
        tune.config.AngularDeviation = 0;
        tune.angles[0] = std::numeric_limits<float>::quiet_NaN();
        EXPECT_FALSE(Load(tune));
        tune.angles[0] = 90;
        tune.child = {1, 4};
        EXPECT_FALSE(Load(tune));
        const Tune<2> duplicate{{0, 720}};
        EXPECT_FALSE(Load(duplicate));
        EXPECT_EQ(0u, Sample::initialized);
    }
}
