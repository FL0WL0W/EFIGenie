#pragma once

#include "CircularBuffer.h"
#include "ICommunicationService.h"
#include "Operations/Interpreter.h"
#include <cstdlib>
#include <cstring>
#include <new>

namespace EFIGenie
{
    // Transport callbacks may run in an interrupt. Copy the request before
    // the transport reuses its buffer and evaluate the reader in Loop().
    class DiagnosticRequestQueue
    {
        struct Request
        {
            void *Responder;
            EmbeddedIOServices::ICommunicationService *Reply;
            size_t Length;
            void (*Dispatch)(const Request *);
        };
        EmbeddedIOServices::CircularBuffer<Request *, 4> _requests;

    public:
        ~DiagnosticRequestQueue() { Clear(); }

        template<class Handler>
        bool Push(Handler *handler, EmbeddedIOServices::ICommunicationService *reply,
                  const void *data, size_t length)
        {
            if (length > SIZE_MAX - sizeof(Request)) return false;
            void *storage = std::malloc(sizeof(Request) + length);
            if (!storage) return false;
            auto *request = new (storage) Request{handler, reply, length, [](const Request *r) {
                static_cast<Handler *>(r->Responder)->Receive(r->Reply, r + 1, r->Length);
            }};
            std::memcpy(request + 1, data, length);
            if (_requests.Push(request)) return true;
            std::free(request);
            return false;
        }

        void Process()
        {
            Request *request;
            if (!_requests.Pop(request)) return;
            request->Dispatch(request);
            std::free(request);
        }

        void Clear()
        {
            Request *request;
            while (_requests.Pop(request)) std::free(request);
        }
    };

    template<const OperationArchitecture::Interpreter *Owner>
    inline DiagnosticRequestQueue DiagnosticRequests;
}
