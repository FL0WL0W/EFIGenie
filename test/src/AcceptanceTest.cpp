#include "gtest/gtest.h"
#include "EngineMain.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(EngineAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::EngineMain<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        using OperationArchitecture::Instruction;
        uint32_t words[] = {
            0, 1, EFIGenie::ConfigHeader::IndexedFormat, 2, 10001, 10005,
            Instruction{0, 8}.Word, 0, Instruction{0, 8}.Word, 0, Instruction{1, 12}.Word, 0, 0,
            Instruction{0, 8}.Word, 0, 0
        };
        words[0] = sizeof(words) - 8;
        *reinterpret_cast<uint8_t *>(&words[11]) = OperationArchitecture::BOOLEAN;
        *reinterpret_cast<uint8_t *>(&words[12]) = 1;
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
