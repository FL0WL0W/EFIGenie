#include "Operations/EFIGenieOperationRegistry.h"
#include "gtest/gtest.h"

namespace
{
    using namespace EFIGenie;
    using namespace OperationArchitecture;
    Interpreter interpreter;
    VariableMap variables;
    using Services = EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>;
    constexpr auto &entries = EFIGenieOperationRegistry<Services>::Entries<&variables>;

    class EngineCycleCounterTests : public testing::Test
    {
    protected:
        Instruction instruction{0, 4};
        Operation<&interpreter> counter;
        alignas(4) EnginePosition position;

        void SetUp() override
        {
            static constexpr uint32_t id = 40014;
            Root root{{2, 1}};
            ASSERT_TRUE(interpreter.Load(&instruction, sizeof(instruction), {&id, 1},
                entries.data(), entries.size(), &root, 1));
            counter.Address = root.Address;
            position.Synced = true;
            position.PositionDot = 3600;
        }

        void TearDown() override { interpreter.Clear(); }

        void Sample(float angle, uint32_t expected)
        {
            position.Position = angle;
            ++position.CalculatedTick;
            const auto [revolutions, cycles] = counter.Execute<uint32_t, uint32_t>(position);
            EXPECT_EQ(expected, revolutions) << angle;
            EXPECT_EQ(expected / 2, cycles) << angle;
        }
    };

    TEST_F(EngineCycleCounterTests, CountsForwardCrossingsAcrossTimerAndCrankWrap)
    {
        position.CalculatedTick = UINT32_MAX - 2;
        Sample(300, 0);
        Sample(359, 0);
        Sample(0, 1);
        Sample(359.9f, 1);
        Sample(0.1f, 1);
        Sample(120, 1);
        Sample(240, 1);
        Sample(360, 2);
        Sample(0, 2);
    }

    TEST_F(EngineCycleCounterTests, CamAcquisitionAndLossDoNotAddRevolutions)
    {
        Sample(30, 0);
        position.Sequential = true;
        Sample(391, 0);
        Sample(510, 0);
        Sample(635, 0);
        Sample(720, 1);
        Sample(110, 1);
        Sample(220, 1);
        Sample(350, 1);
        Sample(361, 2);
        position.Sequential = false;
        Sample(2, 2);
    }

    TEST_F(EngineCycleCounterTests, IgnoresRepeatedAndOlderTicks)
    {
        position.CalculatedTick = 100;
        Sample(350, 0);
        position.CalculatedTick = 100;
        Sample(1, 0);
        position.CalculatedTick = 80;
        Sample(1, 0);
        position.CalculatedTick = 101;
        Sample(1, 1);
    }

    TEST_F(EngineCycleCounterTests, ResetsAndReseedsOnStopLostSyncAndBadData)
    {
        Sample(355, 0);
        Sample(5, 1);
        position.Synced = false;
        Sample(350, 0);
        position.Synced = true;
        Sample(1, 0);
        Sample(140, 0);
        Sample(280, 0);
        Sample(0, 1);
        position.PositionDot = 0;
        Sample(0, 0);
        position.PositionDot = 100;
        Sample(355, 0);
        Sample(1, 1);
        Sample(NAN, 0);
        Sample(1, 0);
    }
}
