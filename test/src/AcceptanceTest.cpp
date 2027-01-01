#include "gtest/gtest.h"
#include "EFIGenieProgram.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(EngineAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::EFIGenieProgram<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        using OperationArchitecture::Instruction;
        uint32_t words[] = {
            0, 0, EFIGenie::ConfigHeader::ProgramFormat, 0, 1, 1, 10001, 0x27,
            Instruction{0, 8}.Word, 0, Instruction{0, 8}.Word, 0, Instruction{0, 8}.Word, 0, 0
        };
        const auto processor = EFIGenie::ProcessorDefinition::Native();
        std::memcpy(words, &processor, sizeof(processor));
        words[3] = sizeof(words) - 20;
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
