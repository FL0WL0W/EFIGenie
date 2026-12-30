#pragma once

#include "CommunicationHandlers/CommunicationHandler_UDSDIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    struct Operation_RegisterDIDConfig
    {
        uint32_t ResponderId;
        uint16_t DID;
        uint8_t Reserved[2];

        OperationArchitecture::Root Source() const
        {
            return {DiagnosticSignature, reinterpret_cast<const OperationArchitecture::Instruction *>(this + 1)};
        }
    };

    template<OperationArchitecture::Interpreter *const &Interpreter,
             EmbeddedIOOperations::ServiceRegistry *const &Registry>
    struct Operation_RegisterDID : OperationArchitecture::ConfiguredOperation<Operation_RegisterDIDConfig>
    {
        static constexpr auto ChildSignature = DiagnosticSignature;

        bool Initialize() const
        {
            const auto &config = Configuration();
            auto *responder = Registry->TryGet<CommunicationHandler_UDSDIDResponder<Interpreter>>(config.ResponderId);
            return responder && responder->RegisterDID(config.DID, config.Source());
        }
    };
}
