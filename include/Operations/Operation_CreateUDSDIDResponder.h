#pragma once

#include "CommunicationHandlers/CommunicationHandler_UDSDIDResponder.h"
#include "Operations/Binding.h"
#include "ServiceRegistry.h"

namespace EFIGenie
{
    struct Operation_CreateUDSDIDResponderConfig
    {
        uint32_t ServiceId;
        uint32_t CommunicationServiceId;
    };

    template<OperationArchitecture::Interpreter *const &Interpreter,
             EmbeddedIOOperations::ServiceRegistry *const &Registry>
    struct Operation_CreateUDSDIDResponder
        : OperationArchitecture::ConfiguredOperation<Operation_CreateUDSDIDResponderConfig>
    {
        bool Initialize() const
        {
            const auto &config = Configuration();
            auto *service = Registry->TryGet<EmbeddedIOServices::ICommunicationService>(config.CommunicationServiceId);
            return service && Registry->Create<CommunicationHandler_UDSDIDResponder<Interpreter>>(
                config.ServiceId, service, &DiagnosticRequests<Interpreter>);
        }
    };
}
