#pragma once

#include "CRC.h"
#include "Operations/EFIGenieOperationRegistry.h"

namespace EFIGenie
{
    struct ConfigHeader
    {
        uint32_t Length; // Bytes after the length word, excluding the CRC.
        uint32_t VariableCount;

        const void *Instructions() const { return this + 1; }
        size_t InstructionBytes() const { return Length - sizeof(VariableCount); }
        size_t TotalBytes() const { return sizeof(Length) + Length + sizeof(uint32_t); }

        static const ConfigHeader *Read(const void *config, size_t capacity)
        {
            constexpr size_t overhead = sizeof(uint32_t) * 2; // Length and CRC.
            if (!config || reinterpret_cast<uintptr_t>(config) % alignof(ConfigHeader) ||
                capacity < sizeof(ConfigHeader) + sizeof(uint32_t)) return nullptr;

            const auto *header = static_cast<const ConfigHeader *>(config);
            const size_t length = header->Length;
            if (length < sizeof(VariableCount) || length % 4 || length > capacity - overhead)
                return nullptr;

            const size_t crcOffset = sizeof(Length) + length;
            const auto expected = static_cast<const uint32_t *>(config)[crcOffset / sizeof(uint32_t)];
            if (EmbeddedIOServices::CRC::CRC32(config, crcOffset) != expected) return nullptr;
            if (header->VariableCount > (SIZE_MAX - sizeof(size_t)) / sizeof(OperationArchitecture::Variable))
                return nullptr;
            return header;
        }
    };
    static_assert(sizeof(ConfigHeader) == 8);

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
            Variables->Clear();
        }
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
                                   entries.data(), entries.size(), requests, R)) return false;

            for (size_t i = 0; i < R; ++i)
                operations[i].Target.Address = requests[i].Address;
            return true;
        }
    };
}
