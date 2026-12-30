#pragma once

#include "CommunicationHandlers/DiagnosticRequestQueue.h"
#include "CommunicationHandlers/CommunicationHandler_OBD2PIDResponder.h"

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    class CommunicationHandler_UDSDIDResponder
    {
        using Operation = OperationArchitecture::Operation<Owner>;
        using PIDResponder = CommunicationHandler_OBD2PIDResponder<Owner>;
        EmbeddedIOServices::ICommunicationService *_communicationService;
        EmbeddedIOServices::communication_receive_callback_id_t _receiveCallbackId = 0;
        std::map<uint16_t, Operation> _operations;
        std::map<uint8_t, PIDResponder *> _pidMirrors;

    public:
        explicit CommunicationHandler_UDSDIDResponder(EmbeddedIOServices::ICommunicationService *service,
                                                      DiagnosticRequestQueue *queue = nullptr)
            : _communicationService(service)
        {
            if (service)
                _receiveCallbackId = service->RegisterReceiveCallBack(
                    [this, queue](auto *reply, const void *data, size_t length) -> size_t {
                        if (!queue) return Receive(reply, data, length);
                        if (!data || !length || *static_cast<const uint8_t *>(data) != 0x22) return 0;
                        if (!queue->Push(this, reply, data, length) && reply->Ready())
                        {
                            const uint8_t busy[] = {0x7f, 0x22, 0x21};
                            reply->Send(busy, sizeof(busy));
                        }
                        return length;
                    });
        }

        ~CommunicationHandler_UDSDIDResponder()
        {
            if (_communicationService) _communicationService->UnRegisterReceiveCallBack(_receiveCallbackId);
        }

        CommunicationHandler_UDSDIDResponder(const CommunicationHandler_UDSDIDResponder &) = delete;
        CommunicationHandler_UDSDIDResponder &operator=(const CommunicationHandler_UDSDIDResponder &) = delete;

        // The validated root must belong to Owner and outlive the registration.
        bool RegisterDID(uint16_t did, OperationArchitecture::Root source)
        {
            if (!source.Address || source.Signature != DiagnosticSignature) return false;
            _operations.insert_or_assign(did, Operation{source.Address});
            return true;
        }

        void UnregisterDID(uint16_t did) { _operations.erase(did); }
        void Clear() { _operations.clear(); }

        // Mirrors are independent of the tune. Explicit DIDs take precedence.
        bool RegisterOBD2PIDMirror(uint8_t highByte, PIDResponder *responder)
        {
            if (!responder) return false;
            _pidMirrors[highByte] = responder;
            return true;
        }

        void UnregisterOBD2PIDMirror(uint8_t highByte) { _pidMirrors.erase(highByte); }

        size_t Receive(EmbeddedIOServices::ICommunicationService *reply, const void *data, size_t length)
        {
            const auto *request = static_cast<const uint8_t *>(data);
            if (!request || !length || request[0] != 0x22) return 0;
            const auto negative = [&](uint8_t code) {
                const uint8_t response[] = {0x7f, 0x22, code};
                if (reply->Ready()) reply->Send(response, sizeof(response));
                return length;
            };
            if (length < 3 || length % 2 == 0) return negative(0x13);

            // Validate registrations before executing any part of a multi-DID read.
            const auto id = [&](size_t i) { return uint16_t(request[i] << 8 | request[i+1]); };
            for (size_t i = 1; i < length; i += 2)
                if (!_operations.count(id(i)) && !_pidMirrors.count(request[i])) return negative(0x31);

            std::vector<uint8_t> response{0x62};
            for (size_t i = 1; i < length; i += 2)
            {
                response.push_back(request[i]);
                response.push_back(request[i+1]);
                const auto it = _operations.find(id(i));
                const bool success = it != _operations.end()
                    ? AppendOperationResult(it->second, response)
                    : _pidMirrors.find(request[i])->second->AppendPID(request[i+1], response);
                if (!success) return negative(0x31);
            }
            if (reply->Ready()) reply->Send(response.data(), response.size());
            return length;
        }
    };
}
