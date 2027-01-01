#pragma once

#include "Config.h"
#include "Program.h"
#include "Operations/EFIGenieOperationRegistry.h"

namespace EFIGenie
{
    template<OperationArchitecture::VariableMap *Variables, class Services>
    class EFIGenieProgram
    {
        static constexpr auto Owner = Services::Interpreter;
        static constexpr auto &Entries = EFIGenieOperationRegistry<Services>::template Entries<Variables>;
        using Program = OperationArchitecture::Program<Owner>;
        Program _program;
        bool _running = false;

        bool Load(const ConfigHeader &header)
        {
            const auto *first = static_cast<const OperationArchitecture::Instruction *>(header.Instructions());
            const auto bytes = header.InstructionBytes();
            const OperationArchitecture::OperationTable ids{header.OperationIds(), header.OperationCount};
            return _program.Load(first, bytes, header.Phases(), ids, Entries.data(), Entries.size(),
                                 Variables, header.VariableCount);
        }

    public:
        EFIGenieProgram() = default;
        EFIGenieProgram(const EFIGenieProgram &) = delete;
        EFIGenieProgram &operator=(const EFIGenieProgram &) = delete;
        ~EFIGenieProgram() { if (_running) Stop(); }

        bool Start(const void *config, size_t capacity, size_t &sizeOut, uint8_t target = 0)
        {
            Stop();
            sizeOut = 0;
            const auto *header = ConfigHeader::Read(config, capacity, target);
            if (!header || !Load(*header))
            {
                Stop();
                return false;
            }
            _running = true;
            sizeOut = header->TotalBytes();
            _program.Execute(Program::Startup);
            return true;
        }

        void Loop()
        {
            if (!_running) return;
            DiagnosticRequests<Owner>.Process();
            _program.Execute(Program::Loop);
        }

        bool Running() const { return _running; }
        void Stop()
        {
            _running = false;
            DiagnosticRequests<Owner>.Clear();
            Services::Registry->ClearTune();
            _program.Clear();
        }
        size_t StateBytes() const { return Owner->StateBytes(); }
        size_t StateCapacity() const { return Owner->StateCapacity(); }
        size_t InstanceCount() const { return Owner->InstanceCount(); }
    };
}
