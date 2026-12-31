#pragma once

#include "CommunicationHandlers/CommunicationHandler_OBD2PIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_RegisterPIDConfig
    {
        uint32_t ResponderId;
        uint8_t PID;
        uint8_t Reserved[3];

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
    struct Operation_RegisterPID
    {
        const Operation_RegisterPIDConfig<Owner> &_config;

        bool Initialize() const
        {
            const auto source = _config.Source();
            if (!source.Initialize()) return false;
            auto *responder = Registry->TryGet<CommunicationHandler_OBD2PIDResponder<Owner>>(_config.ResponderId);
            return responder && responder->RegisterPID(_config.PID, {DiagnosticSignature, source.Address});
        }
    };
}
