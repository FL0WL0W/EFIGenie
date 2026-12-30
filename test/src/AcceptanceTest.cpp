#include "gtest/gtest.h"
#include "EngineMain.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(EngineAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::EngineMain<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        uint32_t words[] = {0, 1, 10001,8, 10001,8, 10005,16, 0,0, 10001,8, 0};
        words[0] = sizeof(words) - 8;
        *reinterpret_cast<uint8_t *>(&words[8]) = OperationArchitecture::BOOLEAN;
        *reinterpret_cast<uint8_t *>(&words[9]) = 1;
        auto &crc = words[sizeof(words) / 4 - 1];
        crc = EmbeddedIOServices::CRC::CRC32(words, sizeof(words) - 4);
        size_t consumed = 0;
        ASSERT_TRUE(runtime.Start(words, sizeof(words), consumed));
        EXPECT_EQ(consumed, sizeof(words));
        EXPECT_NE(variables.Get(1), nullptr);
        runtime.Loop();
        runtime.Stop();
        EXPECT_EQ(variables.Get(1), nullptr);
        ++crc;
        EXPECT_FALSE(runtime.Start(words, sizeof(words), consumed));
        EXPECT_EQ(consumed, 0u);
    }
}
