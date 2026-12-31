#include "gtest/gtest.h"
#include "ExpanderMain.h"

namespace
{
    OperationArchitecture::VariableMap variables;
    OperationArchitecture::Interpreter interpreter;

    TEST(ExpanderAcceptanceTest, RejectsLegacyAndMalformedTunesEvenWithValidCrc)
    {
        EFIGenie::ExpanderMain<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        auto reject = [&](auto &words) {
            words[0] = sizeof(words) - 8;
            words[std::size(words) - 1] = EmbeddedIOServices::CRC::CRC32(words, sizeof(words) - 4);
            size_t consumed = 1;
            EXPECT_FALSE(runtime.Start(words, sizeof(words), consumed));
            EXPECT_EQ(consumed, 0u);
            EXPECT_FALSE(runtime.Running());
        };
        uint32_t legacy[] = {0, 1, 10001, 8, 0};
        reject(legacy);
        uint32_t words[] = {0, 1, EFIGenie::ConfigHeader::IndexedFormat, 1, 10001, 2, 0, 0};
        words[2] = 0x45010c14; // Version 1 stored the child before the variable IDs.
        reject(words);
        words[2] = 0x45020c14; // Version 2 omitted the group count.
        reject(words);
        words[2] = 0x45030818; // Same version, 8 index bits and 24 size bits.
        reject(words);
        words[2] = EFIGenie::ConfigHeader::IndexedFormat;
        for (auto count : {0u, 2u, 4097u, UINT32_MAX})
        {
            words[3] = count;
            reject(words);
        }
        words[3] = 1;
        words[4] = UINT32_MAX;
        reject(words);
        words[4] = 10001;
        words[5] = OperationArchitecture::Instruction{1, 8}.Word;
        reject(words);
    }

    TEST(ExpanderAcceptanceTest, StartsLoopsAndRejectsCorruptTune)
    {
        EFIGenie::ExpanderMain<&variables, EmbeddedIOOperations::EmbeddedIOOperationServices<&interpreter>> runtime;
        uint32_t words[] = {0, 1, EFIGenie::ConfigHeader::IndexedFormat, 1, 10001,
                            OperationArchitecture::Instruction{0, 8}.Word, 0, 0};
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
