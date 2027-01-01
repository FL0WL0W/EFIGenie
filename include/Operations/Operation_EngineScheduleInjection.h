#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/CompletedPulse.h"
#include "Operation_EnginePosition.h"
#include "Operations/Binding.h"
#include <tuple>

namespace EFIGenie
{
    enum Operation_EngineScheduleInjection_InjectAt : uint8_t
    {
        Begin = 0,
        Middle = 1,
        End = 2
    };

    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_EngineScheduleInjectionConfig
    {
        float TDC;
        Operation_EngineScheduleInjection_InjectAt InjectAt;

        OperationArchitecture::Operation<Owner> Output() const
        {
            return {OperationArchitecture::Data<OperationArchitecture::Instruction>(this)};
        }

        bool Validate(size_t size) const
        {
            if (InjectAt > End) return false;
            const auto child = Output();
            return child.Validate({0, 1}) && sizeof(*this) + child.Address->Size() == size;
        }
    };

    template<EmbeddedIOServices::ITimerService *const &TimerService,
             OperationArchitecture::Interpreter *const &Owner>
    class Operation_EngineScheduleInjection
    {
    public:
        const Operation_EngineScheduleInjectionConfig<Owner> &_config;

    private:
        using tick_t = EmbeddedIOServices::tick_t;
        using ITimerService = EmbeddedIOServices::ITimerService;

        CompletedPulse _completed;

    protected:
        EmbeddedIOServices::Task _openTask{nullptr};
        EmbeddedIOServices::Task _closeTask{nullptr};
        volatile tick_t _lastOpenTick = 0;
        volatile bool _open = false;

    public:
        explicit Operation_EngineScheduleInjection(const Operation_EngineScheduleInjectionConfig<Owner> &config) : _config(config) { }

        bool Initialize()
        {
            if (!_config.Output().Initialize()) return false;
            _openTask.CallBack = [this]() { this->Open(); };
            _closeTask.CallBack = [this]() { this->Close(); };
            return true;
        }

        ~Operation_EngineScheduleInjection()
        {
            if (!_openTask.CallBack) return;
            CancelTasks(*TimerService, &_openTask, &_closeTask);
            if (_open) Close();
        }

        Operation_EngineScheduleInjection(const Operation_EngineScheduleInjection &) = delete;
        Operation_EngineScheduleInjection &operator=(const Operation_EngineScheduleInjection &) = delete;

        std::tuple<tick_t, tick_t> Execute(EnginePosition enginePosition, bool enable,
            float injectionPulseWidth, float injectionPosition)
        {
            Schedule(enginePosition, enable, injectionPulseWidth, injectionPosition);
            return _completed.Read();
        }

        std::tuple<tick_t, tick_t> Schedule(const EnginePosition &enginePosition, bool enable,
            float injectionPulseWidth, float injectionPosition)
        {
            const tick_t ticksPerSecond = TimerService->GetTicksPerSecond();
            tick_t pulseTicks = static_cast<tick_t>(injectionPulseWidth * ticksPerSecond + 0.5f);
            if(pulseTicks == 0 && injectionPulseWidth > 0)
                pulseTicks = 1;

            if(enginePosition.Synced == false || !enable)
            {
                TimerService->UnScheduleTask(&_openTask);
                //if we are open
                if(_open)
                {
                    //and have no matching close event, schedule one
                    if(!_closeTask.Scheduled)
                    {
                        const tick_t closeAt = _lastOpenTick + pulseTicks;
                        TimerService->ScheduleTask(&_closeTask, closeAt);
                        _lastOpenTick = 0;
                    }

                    return std::tuple<tick_t, tick_t>(0, _closeTask.ScheduledTick);
                }

                return std::tuple<tick_t, tick_t>(0, 0);
            }

            const uint16_t cycleDegrees = enginePosition.Sequential? 720 : 360;
            const float ticksPerDegree = ticksPerSecond / enginePosition.PositionDot;
            const tick_t ticksPerCycle = static_cast<tick_t>(cycleDegrees * ticksPerDegree);

            // Handle 100% duty cycle - keep injector continuously open
            if(pulseTicks >= ticksPerCycle)
            {
                // Unschedule any pending close events since we want to stay open
                TimerService->UnScheduleTask(&_closeTask);
                // If not already open, open the injector
                if(!_open)
                {
                    TimerService->ScheduleTask(&_openTask, enginePosition.CalculatedTick);
                }
                return std::tuple<tick_t, tick_t>(enginePosition.CalculatedTick, 0);
            }

            // Normal duty cycle operation
            float delta = _config.TDC - injectionPosition - enginePosition.Position;
            delta -= (static_cast<int16_t>(delta) / cycleDegrees) * cycleDegrees;
            if(delta < 0)
                delta += cycleDegrees;
            tick_t openAt = static_cast<tick_t>(ticksPerDegree * delta) + enginePosition.CalculatedTick - (ticksPerCycle << 1) - ((pulseTicks * _config.InjectAt) / 2);

            //check _lastOpenTick is within range and _openTask is not scheduled
            if( !_openTask.Scheduled &&
                (_lastOpenTick == 0 ||
                ITimerService::TickLessThanTick(_lastOpenTick + pulseTicks, enginePosition.CalculatedTick - ((ticksPerCycle * 3) / 2)) ||
                ITimerService::TickLessThanTick(enginePosition.CalculatedTick + ((ticksPerCycle * 3) / 2), _lastOpenTick)))
            {
                //if it is not within range, set it to what would be the previous open
                _lastOpenTick = openAt;
                while(ITimerService::TickLessThanTick(_lastOpenTick, enginePosition.CalculatedTick - ticksPerCycle))
                    _lastOpenTick += ticksPerCycle;
            }

            // if we aren't open, schedule the open event
            const uint32_t lastOpenTickBeforeOpenCheck = _lastOpenTick;
            tick_t closeAt = 0;
            if(!_open)
            {
                while(ITimerService::TickLessThanTick(openAt - (ticksPerCycle / 2), lastOpenTickBeforeOpenCheck))
                    openAt += ticksPerCycle;
                closeAt = openAt + pulseTicks;

                //schedule open event
                TimerService->ScheduleTask(&_openTask, openAt);
            }

            // if we are open. schedule close based on when it was opened
            if(_open)
            {
                //schedule close based off the last open tick
                while(ITimerService::TickLessThanTick(openAt - (ticksPerCycle / 2), _lastOpenTick))
                    openAt += ticksPerCycle;
                closeAt = _lastOpenTick + pulseTicks;

                // Safety check: ensure close doesn't occur after next open (can happen with RPM increase)
                // If close would occur after next open, don't close and just stay open for the next cycle
                if(ITimerService::TickLessThanTick(openAt, closeAt))
                {
                    // Unschedule any pending close events since we want to stay open
                    TimerService->UnScheduleTask(&_closeTask);
                    // If injector closed (close task fired before unscheduling), re-open immediately
                    if(!_open)
                    {
                        TimerService->ScheduleTask(&_openTask, enginePosition.CalculatedTick);
                        return std::tuple<tick_t, tick_t>(enginePosition.CalculatedTick, 0);
                    }
                    // Schedule the next open task to maintain the cycle tracking (Open() will update _lastOpenTick)
                    TimerService->ScheduleTask(&_openTask, openAt);
                    return std::tuple<tick_t, tick_t>(openAt, 0);
                }

                //schedule close
                TimerService->ScheduleTask(&_closeTask, closeAt);
                TimerService->ScheduleTask(&_openTask, openAt);
            }
            //if we are not open, just use the previously calculated close tick.
            else
            {
                TimerService->ScheduleTask(&_closeTask, closeAt);
            }

            //return the ticks of the open and close. for debugging purposes
            return std::tuple<tick_t, tick_t>(openAt, closeAt);
        }

        void Open()
        {
            _config.Output().Execute(true);
            if(!_open)
            {
                _completed.Start(_openTask.ExecutedTick);
                _lastOpenTick = _openTask.ExecutedTick == 0? 1 : _openTask.ExecutedTick;
            }
            _open = true;
        }

        void Close()
        {
            _config.Output().Execute(false);
            if (_open) _completed.Finish(_closeTask.ExecutedTick);
            _open = false;
        }
    };
}
