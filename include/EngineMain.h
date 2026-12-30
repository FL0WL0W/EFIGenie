#pragma once

#include "Config.h"

namespace EFIGenie
{
    template<OperationArchitecture::VariableMap *Variables, class Services>
    class EngineMain : public Config<Variables, Services>
    {
        using Operation = OperationArchitecture::Operation<Services::Interpreter>;
        Operation _inputs;
        Operation _sync;
        Operation _main;
        bool _syncedOnce = false;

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

            Operation preSync;
            if (!this->LoadOperations(*header, {
                _inputs,
                preSync,
                {_sync, {1, 0}},
                _main
            }))
            {
                this->Stop();
                return false;
            }

            _syncedOnce = false;
            sizeOut = header->TotalBytes();
            this->_running = true;

            _inputs.Execute();
            preSync.Execute();
            return true;
        }

        void Loop()
        {
            if (!this->Running()) return;
            DiagnosticRequests<Services::Interpreter>.Process();
            _inputs.Execute();
            if (!_syncedOnce) _syncedOnce = _sync.template Execute<bool>();
            if (_syncedOnce) _main.Execute();
        }
    };
}
