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
    {
        const Operation_CreateUDSDIDResponderConfig &_config;

        bool Initialize() const
        {
            auto *service = Registry->TryGet<EmbeddedIOServices::ICommunicationService>(_config.CommunicationServiceId);
            return service && Registry->Create<CommunicationHandler_UDSDIDResponder<Interpreter>>(
                _config.ServiceId, service, &DiagnosticRequests<Interpreter>);
        }
    };
}
