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
    {
        const Operation_CreateOBD2PIDResponderConfig &_config;

        bool Initialize() const
        {
            auto *service = Registry->TryGet<EmbeddedIOServices::ICommunicationService>(_config.CommunicationServiceId);
            return service && Registry->Create<CommunicationHandler_OBD2PIDResponder<Interpreter>>(
                _config.ServiceId, service, &DiagnosticRequests<Interpreter>);
        }
    };
}
