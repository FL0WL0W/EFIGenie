#pragma once

#include "CommunicationHandlers/CommunicationHandler_OBD2PIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    struct Operation_CreateOBD2PIDResponderConfig
    {
        uint32_t ServiceId;
        uint32_t CommunicationServiceId;
    };

    template<OperationArchitecture::Interpreter *const &Interpreter,
             EmbeddedIOOperations::ServiceRegistry *const &Registry>
    struct Operation_CreateOBD2PIDResponder
        : OperationArchitecture::ConfiguredOperation<Operation_CreateOBD2PIDResponderConfig>
    {
        bool Initialize() const
        {
            const auto &config = Configuration();
            auto *service = Registry->TryGet<EmbeddedIOServices::ICommunicationService>(config.CommunicationServiceId);
            return service && Registry->Create<CommunicationHandler_OBD2PIDResponder<Interpreter>>(
                config.ServiceId, service, &DiagnosticRequests<Interpreter>);
        }
    };
}
