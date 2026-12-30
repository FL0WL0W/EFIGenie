#include "gtest/gtest.h"
#include "ExpanderMain.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(ExpanderAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::ExpanderMain<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        uint32_t words[] = {0, 1, 10001,8, 0};
        words[0] = sizeof(words) - 8;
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
