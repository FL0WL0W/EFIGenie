#pragma once

#include "CommunicationHandlers/DiagnosticRequestQueue.h"
#include "ICommunicationService.h"
#include "CommunicationHandlers/DiagnosticDataPayload.h"
#include <map>

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    class CommunicationHandler_OBD2PIDResponder
    {
        using Operation = OperationArchitecture::Operation<Owner>;
        EmbeddedIOServices::ICommunicationService *_communicationService;
        EmbeddedIOServices::communication_receive_callback_id_t _receiveCallbackId = 0;
        std::map<uint8_t, Operation> _operations;

    public:
        explicit CommunicationHandler_OBD2PIDResponder(EmbeddedIOServices::ICommunicationService *service,
                                                       DiagnosticRequestQueue *queue = nullptr)
            : _communicationService(service)
        {
            if (service)
                _receiveCallbackId = service->RegisterReceiveCallBack(
                    [this, queue](auto *reply, const void *data, size_t length) -> size_t {
                        if (!queue) return Receive(reply, data, length);
                        if (!data || length < 2 || *static_cast<const uint8_t *>(data) != 0x01) return 0;
                        queue->Push(this, reply, data, 2);
                        // Consume the entire frame so trailing bytes cannot start a second service.
                        return length;
                    });
        }

        ~CommunicationHandler_OBD2PIDResponder()
        {
            if (_communicationService) _communicationService->UnRegisterReceiveCallBack(_receiveCallbackId);
        }

        CommunicationHandler_OBD2PIDResponder(const CommunicationHandler_OBD2PIDResponder &) = delete;
        CommunicationHandler_OBD2PIDResponder &operator=(const CommunicationHandler_OBD2PIDResponder &) = delete;

        // The validated root must belong to Owner and outlive the registration.
        bool RegisterPID(uint8_t pid, OperationArchitecture::Root source)
        {
            if (!source.Address || source.Signature != DiagnosticSignature) return false;
            _operations.insert_or_assign(pid, Operation{source.Address});
            return true;
        }

        void UnregisterPID(uint8_t pid) { _operations.erase(pid); }
        void Clear() { _operations.clear(); }

        bool AppendPID(uint8_t pid, std::vector<uint8_t> &response) const
        {
            if (pid % 0x20)
            {
                const auto it = _operations.find(pid);
                return it != _operations.end() && AppendOperationResult(it->second, response);
            }

            // Each bitmap advertises the next 32 PIDs in network bit order.
            const size_t offset = response.size();
            response.resize(offset + 4);
            const unsigned nextPage = unsigned(pid) + 0x20;
            for (auto it = _operations.upper_bound(pid); it != _operations.end(); ++it)
            {
                if (it->first > nextPage)
                {
                    response[offset + 3] |= 1;
                    break;
                }
                const unsigned bit = it->first - pid - 1;
                response[offset + bit / 8] |= 0x80 >> (bit % 8);
            }
            return true;
        }

        size_t Receive(EmbeddedIOServices::ICommunicationService *reply, const void *data, size_t length)
        {
            const auto *request = static_cast<const uint8_t *>(data);
            if (!request || length < 2 || request[0] != 0x01) return 0;
            std::vector<uint8_t> response{0x41, request[1]};
            if (AppendPID(request[1], response) && reply->Ready())
                reply->Send(response.data(), response.size());
            return 2;
        }
    };
}
