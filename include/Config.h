#pragma once

#include "CRC.h"
#include "Operations/Interpreter.h"

namespace EFIGenie
{
    // Read as bytes even on a machine with the opposite endianness.
    struct ProcessorDefinition
    {
        static constexpr uint8_t E78 = 1;
        uint8_t Marker;
        uint8_t Target;
        uint8_t Layout[6];

        template<typename T>
        static constexpr uint8_t Code()
        {
            static_assert(alignof(T) <= 8);
            constexpr bool big = __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__;
            return (big && sizeof(T) > 1 ? 8 : 0) |
                (alignof(T) == 8 ? 3 : alignof(T) == 4 ? 2 : alignof(T) == 2 ? 1 : 0);
        }

        // High nibble first, in VariableType order beginning at UINT8.
        static constexpr ProcessorDefinition Native(uint8_t target = 0)
        {
            return {0xef, target, {
                (Code<uint8_t>() << 4) | Code<uint16_t>(),
                (Code<uint32_t>() << 4) | Code<uint64_t>(),
                (Code<int8_t>() << 4) | Code<int16_t>(),
                (Code<int32_t>() << 4) | Code<int64_t>(),
                (Code<float>() << 4) | Code<double>(),
                Code<bool>() << 4
            }};
        }

        bool Compatible(uint8_t expectedTarget) const
        {
            constexpr auto native = Native();
            if (Marker != native.Marker || (expectedTarget && Target != expectedTarget)) return false;
            for (size_t i = 0; i < sizeof(Layout); ++i)
                if (Layout[i] != native.Layout[i]) return false;
            return true;
        }
    };
    static_assert(sizeof(ProcessorDefinition) == 8);

    struct ConfigHeader
    {
        ProcessorDefinition Processor;
        uint32_t Format;
        uint32_t Length; // Bytes following this word up to the configuration CRC.
        uint32_t VariableCount;
        uint32_t OperationCount;

        static constexpr uint32_t ProgramFormat = 0x45050000
            | (OperationArchitecture::Instruction::IndexBits << 8) | OperationArchitecture::Instruction::SizeBits;
        const uint32_t *OperationIds() const { return reinterpret_cast<const uint32_t *>(this + 1); }
        uint32_t Phases() const { return OperationIds()[OperationCount]; }
        const void *Instructions() const { return OperationIds() + OperationCount + 1; }
        size_t InstructionBytes() const { return Length - (OperationCount + 3) * sizeof(uint32_t); }
        size_t TotalBytes() const { return offsetof(ConfigHeader, VariableCount) + Length + sizeof(uint32_t); }

        static const ConfigHeader *ReadLayout(const void *config, size_t capacity, uint8_t target = 0)
        {
            if (!config || reinterpret_cast<uintptr_t>(config) % alignof(ConfigHeader) ||
                capacity < sizeof(ConfigHeader) + sizeof(uint32_t)) return nullptr;
            const auto *header = static_cast<const ConfigHeader *>(config);
            if (!header->Processor.Compatible(target)) return nullptr;
            if (header->Format != ProgramFormat) return nullptr;

            constexpr size_t overhead = offsetof(ConfigHeader, VariableCount) + sizeof(uint32_t);
            if (header->Length % 4 || header->Length > capacity - overhead ||
                !header->OperationCount || header->OperationCount > OperationArchitecture::Instruction::MaxOperations ||
                header->OperationCount + 3 >= header->Length / sizeof(uint32_t)) return nullptr;
            if (header->VariableCount > (SIZE_MAX - sizeof(size_t)) / sizeof(OperationArchitecture::Variable))
                return nullptr;
            return header;
        }

        static const ConfigHeader *Read(const void *config, size_t capacity, uint8_t target = 0)
        {
            const auto *header = ReadLayout(config, capacity, target);
            if (!header) return nullptr;
            const size_t crcOffset = header->TotalBytes() - sizeof(uint32_t);
            const auto expected = static_cast<const uint32_t *>(config)[crcOffset / sizeof(uint32_t)];
            if (EmbeddedIOServices::CRC::CRC32(config, crcOffset) != expected) return nullptr;
            return header;
        }
    };
    static_assert(sizeof(ConfigHeader) == 24);
}
