#pragma once

#include "Config.h"

namespace EFIGenie
{
    template<OperationArchitecture::VariableMap *Variables, class Services>
    class ExpanderMain : public Config<Variables, Services>
    {
        using Operation = OperationArchitecture::Operation<Services::Interpreter>;
        Operation _main;

    public:
        bool Start(const void *config, size_t capacity, size_t &sizeOut)
        {
            this->Stop();
            sizeOut = 0;
            const auto *header = ConfigHeader::Read(config, capacity);
            if (!header) return false;

            Variables->Initialize(header->VariableCount);
            if (header->VariableCount && !Variables->Get(header->VariableCount))
            {
                this->Stop();
                return false;
            }

            if (!this->LoadOperations(*header, {_main}))
            {
                this->Stop();
                return false;
            }

            sizeOut = header->TotalBytes();
            this->_running = true;
            return true;
        }

        void Loop()
        {
            if (!this->Running()) return;
            DiagnosticRequests<Services::Interpreter>.Process();
            _main.Execute();
        }
    };
}
