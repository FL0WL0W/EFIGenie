#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/Binding.h"
#include "ITimerService.h"

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_EngineInjectorPrimeConfig
    {
        OperationArchitecture::Instruction OutputHeader;

        OperationArchitecture::Operation<Owner> Output() const { return {&OutputHeader}; }

        bool Validate(size_t size) const
        {
            return OutputHeader.Size() == size && Output().Validate({0, 1});
        }
    };

    template<EmbeddedIOServices::ITimerService *const &TimerService,
             OperationArchitecture::Interpreter *const &Owner>
    class Operation_EngineInjectorPrime
    {
    public:
        const Operation_EngineInjectorPrimeConfig<Owner> &_config;

    protected:
        EmbeddedIOServices::Task _closeTask{nullptr};
        volatile bool _open = false;

    public:
        explicit Operation_EngineInjectorPrime(const Operation_EngineInjectorPrimeConfig<Owner> &config) : _config(config) { }

        bool Initialize()
        {
            if (!_config.Output().Initialize()) return false;
            _closeTask.CallBack = [this]() { _config.Output().Execute(false); _open = false; };
            return true;
        }

        ~Operation_EngineInjectorPrime()
        {
            if (!_closeTask.CallBack) return;
            CancelTasks(*TimerService, &_closeTask);
            if (_open) _config.Output().Execute(false);
        }

        Operation_EngineInjectorPrime(const Operation_EngineInjectorPrime &) = delete;
        Operation_EngineInjectorPrime &operator=(const Operation_EngineInjectorPrime &) = delete;

        void Execute(float time)
        {
            _config.Output().Execute(true);
            _open = true;
            TimerService->ScheduleTask(&_closeTask, TimerService->GetTick() +
                static_cast<EmbeddedIOServices::tick_t>(time * TimerService->GetTicksPerSecond()));
        }
    };
}
