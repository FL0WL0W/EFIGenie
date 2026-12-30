#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/Operation.h"
#include <new>
#include "ITimerService.h"

namespace EFIGenie
{
    template<EmbeddedIOServices::ITimerService *const &TimerService,
             OperationArchitecture::Interpreter *const &Interpreter>
    class Operation_EngineInjectorPrime
    {
    protected:
        OperationArchitecture::Operation<Interpreter> _output;
        EmbeddedIOServices::Task _closeTask{nullptr};
        volatile bool _open = false;

    public:
        static constexpr OperationArchitecture::OperationSignature ChildSignature{0, 1};

        static void *Create(OperationArchitecture::StateArena &arena, const void *data)
        {
            return arena.Create<Operation_EngineInjectorPrime>(static_cast<const OperationArchitecture::Instruction *>(data));
        }

        explicit Operation_EngineInjectorPrime(const OperationArchitecture::Instruction *output) :
            _output{output} { }

        void Initialize()
        {
            _closeTask.CallBack = [this]() { _output.Execute(false); _open = false; };
        }

        ~Operation_EngineInjectorPrime()
        {
            if (!_closeTask.CallBack) return;
            CancelTasks(*TimerService, &_closeTask);
            if (_open) _output.Execute(false);
        }

        Operation_EngineInjectorPrime(const Operation_EngineInjectorPrime &) = delete;
        Operation_EngineInjectorPrime &operator=(const Operation_EngineInjectorPrime &) = delete;

        void Execute(float time)
        {
            _output.Execute(true);
            _open = true;
            TimerService->ScheduleTask(&_closeTask, TimerService->GetTick() +
                static_cast<EmbeddedIOServices::tick_t>(time * TimerService->GetTicksPerSecond()));
        }
    };
}
