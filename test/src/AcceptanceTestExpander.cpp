#include "gtest/gtest.h"
#include "EFIGenieProgram.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(ExpanderAcceptanceTest, RejectsLegacyAndMalformedTunesEvenWithValidCrc)
    {
        EFIGenie::EFIGenieProgram<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        uint32_t words[] = {0, 0, EFIGenie::ConfigHeader::ProgramFormat, 0, 1, 1, 10001, 2,
                            OperationArchitecture::Instruction{0, 8}.Word, 0, 0};
        const auto processor = EFIGenie::ProcessorDefinition::Native(1);
        std::memcpy(words, &processor, sizeof(processor));
        words[3] = sizeof(words) - 20;
        auto reject = [&] {
            words[std::size(words) - 1] = EmbeddedIOServices::CRC::CRC32(words, sizeof(words) - 4);
            size_t consumed = 1;
            EXPECT_FALSE(runtime.Start(words, sizeof(words), consumed, 1));
            EXPECT_EQ(consumed, 0u);
            EXPECT_FALSE(runtime.Running());
        };
        auto *bytes = reinterpret_cast<uint8_t *>(words);
        for (size_t i = 0; i < sizeof(processor); ++i)
        {
            bytes[i] ^= 8;
            reject();
            bytes[i] ^= 8;
        }
        words[2] = 0x45040c14;
        reject();
        words[2] = 0x45050818;
        reject();
        words[2] = EFIGenie::ConfigHeader::ProgramFormat;
        for (auto count : {0u, 2u, 4097u, UINT32_MAX})
        {
            words[5] = count;
            reject();
        }
        words[5] = 1;
        words[6] = UINT32_MAX;
        reject();
        words[6] = 10001;
        words[8] = OperationArchitecture::Instruction{1, 8}.Word;
        reject();
    }

    TEST(ExpanderAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::EFIGenieProgram<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        uint32_t words[] = {0, 0, EFIGenie::ConfigHeader::ProgramFormat, 0, 1, 1, 10001, 2,
                            OperationArchitecture::Instruction{0, 8}.Word, 0, 0};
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
