#pragma once

#include "CommunicationHandlers/CommunicationHandler_UDSDIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_RegisterDIDConfig
    {
        uint32_t ResponderId;
        uint16_t DID;
        uint8_t Reserved[2];

        OperationArchitecture::Operation<Owner> Source() const
        {
            return {OperationArchitecture::Data<OperationArchitecture::Instruction>(this)};
        }

        bool Validate(size_t size) const
        {
            const auto child = Source();
            return child.Validate(DiagnosticSignature) && sizeof(*this) + child.Address->Size() == size;
        }
    };

    template<OperationArchitecture::Interpreter *const &Owner,
             EmbeddedIOOperations::ServiceRegistry *const &Registry>
    struct Operation_RegisterDID
    {
        const Operation_RegisterDIDConfig<Owner> &_config;

        bool Initialize() const
        {
            const auto source = _config.Source();
            if (!source.Initialize()) return false;
            auto *responder = Registry->TryGet<CommunicationHandler_UDSDIDResponder<Owner>>(_config.ResponderId);
            return responder && responder->RegisterDID(_config.DID, {DiagnosticSignature, source.Address});
        }
    };
}
