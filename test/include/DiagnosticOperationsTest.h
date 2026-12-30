#pragma once

#include "CommunicationHandlers/CommunicationHandler_UDSDIDResponder.h"
#include "Operations/Binding.h"
#include <gtest/gtest.h>

namespace EFIGenie
{
    class DiagnosticOperationsTest : public testing::Test
    {
    protected:
        using Root = OperationArchitecture::Root;
        inline static OperationArchitecture::Interpreter interpreter;
        using PIDResponder = CommunicationHandler_OBD2PIDResponder<&interpreter>;
        using DIDResponder = CommunicationHandler_UDSDIDResponder<&interpreter>;

        struct Byte { uint8_t Execute() { return 0x7f; } };
        struct Word : OperationArchitecture::ConfiguredOperation<uint32_t>
        {
            static inline unsigned calls;
            uint16_t Execute() const { ++calls; return Configuration(); }
        };
        struct Array
        {
            std::array<uint8_t, 4> Execute() { return {{0x12, 0x34, 0x56, 0x78}}; }
        };
        struct Pointer { void *Execute() { return nullptr; } };
        struct Sink { void Execute(uint16_t) {} };
        struct Pair { std::tuple<uint16_t, uint16_t> Execute() { return {0, 0}; } };
        struct NoOutput { void Execute() {} };
        struct Parameter { uint8_t Execute(uint8_t value) { return value; } };

        Root roots[8] = { {{1, 0}}, {{1, 0}}, {{1, 0}}, {{1, 0}}, {{0, 1}}, {{2, 0}}, {}, {{1, 1}} };
        Root &byte = roots[0];
        Root &word = roots[1];
        Root &array = roots[2];
        Root &pointer = roots[3];
        Root &sink = roots[4];
        Root &pair = roots[5];
        Root &noOutput = roots[6];
        Root &parameter = roots[7];

        void SetUp() override
        {
            using namespace OperationArchitecture;
            static constexpr auto entries = MakeOperations(Bind<Byte>(1), Bind<Word>(2),
                Bind<Array>(3), Bind<Pointer>(4), Bind<Sink>(5), Bind<Pair>(6),
                Bind<NoOutput>(7), Bind<Parameter>(8));
            static constexpr uint32_t ids[] = {1, 2, 3, 4, 5, 6, 7, 8};
            static constexpr uint32_t image[] = {
                Instruction{0, 4}.Word, Instruction{1, 8}.Word, 0x1234, Instruction{2, 4}.Word,
                Instruction{3, 4}.Word, Instruction{4, 4}.Word, Instruction{5, 4}.Word,
                Instruction{6, 4}.Word, Instruction{7, 4}.Word
            };
            Word::calls = 0;
            ASSERT_TRUE(interpreter.Load(image, sizeof(image), {ids, std::size(ids)}, entries.data(), entries.size(), roots, std::size(roots)));
        }

        void TearDown() override { interpreter.Clear(); }
    };
}
