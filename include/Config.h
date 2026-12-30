#pragma once

#include "CRC.h"
#include "Operations/EFIGenieOperationRegistry.h"

namespace EFIGenie
{
    struct ConfigHeader
    {
        uint32_t Length; // Bytes after the length word, excluding the CRC.
        uint32_t VariableCount;
        uint32_t Format;
        uint32_t OperationCount;

        // E, version 1, index bits, size bits. Reject tunes for another layout.
        static constexpr uint32_t IndexedFormat = 0x45010000
            | (OperationArchitecture::Instruction::IndexBits << 8) | OperationArchitecture::Instruction::SizeBits;

        const uint32_t *OperationIds() const { return reinterpret_cast<const uint32_t *>(this + 1); }
        const void *Instructions() const { return OperationIds() + OperationCount; }
        size_t InstructionBytes() const
        {
            return Length - (sizeof(ConfigHeader) - sizeof(Length)) - OperationCount * sizeof(uint32_t);
        }
        size_t TotalBytes() const { return sizeof(Length) + Length + sizeof(uint32_t); }

        static const ConfigHeader *Read(const void *config, size_t capacity)
        {
            constexpr size_t overhead = sizeof(uint32_t) * 2; // Length and CRC.
            if (!config || reinterpret_cast<uintptr_t>(config) % alignof(ConfigHeader) ||
                capacity < sizeof(ConfigHeader) + sizeof(uint32_t)) return nullptr;

            const auto *header = static_cast<const ConfigHeader *>(config);
            const size_t length = header->Length;
            constexpr size_t fixed = sizeof(ConfigHeader) - sizeof(uint32_t);
            if (length < fixed || length % 4 || length > capacity - overhead ||
                header->Format != IndexedFormat || !header->OperationCount ||
                header->OperationCount > OperationArchitecture::Instruction::MaxOperations ||
                header->OperationCount >= (length - fixed) / sizeof(uint32_t)) return nullptr;

            const size_t crcOffset = sizeof(Length) + length;
            const auto expected = static_cast<const uint32_t *>(config)[crcOffset / sizeof(uint32_t)];
            if (EmbeddedIOServices::CRC::CRC32(config, crcOffset) != expected) return nullptr;
            if (header->VariableCount > (SIZE_MAX - sizeof(size_t)) / sizeof(OperationArchitecture::Variable))
                return nullptr;
            return header;
        }
    };
    static_assert(sizeof(ConfigHeader) == 16);

    template<OperationArchitecture::VariableMap *Variables, class Services>
    class Config : public EFIGenieOperationRegistry<Services>
    {
    protected:
        static constexpr auto Interpreter = Services::Interpreter;
        static_assert(Interpreter != nullptr);
        bool _running = false;

    public:
        Config() = default;
        Config(const Config &) = delete;
        Config &operator=(const Config &) = delete;
        ~Config() { if (_running) Stop(); }

        bool Running() const { return _running; }
        void Stop()
        {
            _running = false;
            DiagnosticRequests<Interpreter>.Clear();
            Services::Registry->ClearTune();
            Interpreter->Clear();
        }
        size_t StateBytes() const { return Interpreter->StateBytes(); }
        size_t StateCapacity() const { return Interpreter->StateCapacity(); }
        size_t InstanceCount() const { return Interpreter->InstanceCount(); }
        bool Override(const OperationArchitecture::Instruction *key, const void *config, size_t bytes)
        {
            return Interpreter->Override(key, config, bytes);
        }
        bool Reset(const OperationArchitecture::Instruction *key) { return Interpreter->Reset(key); }

    protected:
        struct StartupOperation
        {
            OperationArchitecture::Operation<Interpreter> &Target;
            OperationArchitecture::OperationSignature Signature;

            StartupOperation(OperationArchitecture::Operation<Interpreter> &target,
                             OperationArchitecture::OperationSignature signature = {})
                : Target(target), Signature(signature) {}
        };

        // Publish the operations only after the interpreter validates the entire tune.
        template<size_t R>
        static bool LoadOperations(const ConfigHeader &header,
                                   const StartupOperation (&operations)[R])
        {
            OperationArchitecture::Root requests[R];
            for (size_t i = 0; i < R; ++i)
                requests[i].Signature = operations[i].Signature;

            constexpr auto &entries = EFIGenieOperationRegistry<Services>::template Entries<Variables>;
            if (!Interpreter->Load(header.Instructions(), header.InstructionBytes(),
                                   {header.OperationIds(), header.OperationCount},
                                   entries.data(), entries.size(), requests, R, Variables, header.VariableCount)) return false;

            for (size_t i = 0; i < R; ++i)
                operations[i].Target.Address = requests[i].Address;
            return true;
        }
    };
}
