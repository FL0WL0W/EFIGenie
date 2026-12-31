#include "Operations/Operation_EnginePosition.h"
#include "gtest/gtest.h"

using namespace EFIGenie;
using namespace OperationArchitecture;
using namespace ReluctorOperations;

namespace UnitTests
{
    TEST(EnginePositionTests, CrankPrioritySelectsTheCorrectRevolutionAcrossCamWrap)
    {
        Operation_EnginePosition position(true);
        alignas(4) ReluctorResult crank;
        alignas(4) ReluctorResult cam;
        crank.Synced = true;
        cam.Synced = true;
        crank.PositionDot = 30000.f;
        cam.PositionDot = 15000.f;

        const auto check = [&](float crankAngle, float camAngle, float expected) {
            crank.Position = crankAngle;
            cam.Position = camAngle;
            const auto result = position.Execute(crank, cam);
            EXPECT_TRUE(result.Synced);
            EXPECT_TRUE(result.Sequential);
            EXPECT_FLOAT_EQ(result.Position, expected);
        };

        check(349.2f, 354.598f, 709.2f);
        check(0.f, 359.998f, 0.f); // crank wraps first
        check(10.8f, 5.398f, 10.8f);
        check(0.f, 179.998f, 360.f); // opposite revolution
        check(359.996f, 0.f, 719.996f); // cam wraps first
    }

    TEST(EnginePositionTests, PositionValuesKeepTheirFlagsAndFitInline)
    {
        struct Large { uint8_t bytes[32]; };
        Variable value = Large{};
        ASSERT_EQ(value.Type, BIGOTHER);

        for (bool synced : {false, true})
        {
            for (bool sequential : {false, true})
            {
                alignas(4) EnginePosition position;
                position.Position = 359.75f;
                position.PositionDot = -123.5f;
                position.CalculatedTick = 0xFEDCBA98U;
                position.Synced = synced;
                position.Sequential = sequential;

                value = position;
                ASSERT_EQ(value.Type, OTHER);
                ASSERT_EQ(value.Size(), 14U);
                Variable copy = value;
                alignas(4) const EnginePosition result = copy;
                EXPECT_EQ(result.Position, position.Position);
                EXPECT_EQ(result.PositionDot, position.PositionDot);
                EXPECT_EQ(result.CalculatedTick, position.CalculatedTick);
                EXPECT_EQ(result.Synced, synced);
                EXPECT_EQ(result.Sequential, sequential);

                value = static_cast<ReluctorResult>(position);
                ASSERT_EQ(value.Type, OTHER);
                ASSERT_EQ(value.Size(), 13U);
                alignas(4) const ReluctorResult crank = value;
                EXPECT_EQ(crank.Position, position.Position);
                EXPECT_EQ(crank.PositionDot, position.PositionDot);
                EXPECT_EQ(crank.CalculatedTick, position.CalculatedTick);
                EXPECT_EQ(crank.Synced, synced);
            }
        }
    }

    TEST(EnginePositionTests, InlinePositionsCanBeBorrowedAndUpdated)
    {
        alignas(4) EnginePosition position;
        Variable value = position;
        auto *engine = static_cast<EnginePosition *>(value);
        ASSERT_NE(engine, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(engine) % 4, 0U);

        position.Position = 540.25f;
        position.CalculatedTick = 123456;
        position.Synced = true;
        position.Sequential = true;
        *engine = position;
        EXPECT_EQ(value.Type, OTHER);
        EXPECT_EQ(value.Size(), sizeof(EnginePosition));
        alignas(4) const EnginePosition result = value;
        EXPECT_EQ(result.Position, position.Position);
        EXPECT_EQ(result.CalculatedTick, position.CalculatedTick);
        EXPECT_TRUE(result.Synced);
        EXPECT_TRUE(result.Sequential);

        value = static_cast<ReluctorResult>(position);
        auto *crank = static_cast<const ReluctorResult *>(value);
        ASSERT_NE(crank, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(crank) % 4, 0U);
        EXPECT_EQ(crank->Position, position.Position);
        EXPECT_TRUE(crank->Synced);

        value = &position;
        EXPECT_EQ(static_cast<EnginePosition *>(value), &position);
        EXPECT_EQ(value.Size(), sizeof(position));
    }
}
