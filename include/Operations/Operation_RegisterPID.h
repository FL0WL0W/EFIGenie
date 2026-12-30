#pragma once

#include "CommunicationHandlers/CommunicationHandler_OBD2PIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    struct Operation_RegisterPIDConfig
    {
        uint32_t ResponderId;
        uint8_t PID;
        uint8_t Reserved[3];

        OperationArchitecture::Root Source() const
        {
            return {DiagnosticSignature, reinterpret_cast<const OperationArchitecture::Instruction *>(this + 1)};
        }
    };

    template<OperationArchitecture::Interpreter *const &Interpreter,
             EmbeddedIOOperations::ServiceRegistry *const &Registry>
    struct Operation_RegisterPID : OperationArchitecture::ConfiguredOperation<Operation_RegisterPIDConfig>
    {
        static constexpr auto ChildSignature = DiagnosticSignature;

        bool Initialize() const
        {
            const auto &config = Configuration();
            auto *responder = Registry->TryGet<CommunicationHandler_OBD2PIDResponder<Interpreter>>(config.ResponderId);
            return responder && responder->RegisterPID(config.PID, config.Source());
        }
    };
}
