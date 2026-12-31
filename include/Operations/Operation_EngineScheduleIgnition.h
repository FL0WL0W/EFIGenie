#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/Binding.h"
#include "Operation_EnginePosition.h"
#include <tuple>

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_EngineScheduleIgnitionConfig
    {
        float TDC;

        OperationArchitecture::Operation<Owner> Output() const
        {
            return {OperationArchitecture::Data<OperationArchitecture::Instruction>(this)};
        }

        bool Validate(size_t size) const
        {
            const auto child = Output();
            return child.Validate({0, 1}) && sizeof(*this) + child.Address->Size() == size;
        }
    };

    template<EmbeddedIOServices::ITimerService *const &TimerService,
             OperationArchitecture::Interpreter *const &Owner>
    class Operation_EngineScheduleIgnition
    {
    public:
        const Operation_EngineScheduleIgnitionConfig<Owner> &_config;

    private:
        using tick_t = EmbeddedIOServices::tick_t;
        using ITimerService = EmbeddedIOServices::ITimerService;

    protected:
        EmbeddedIOServices::Task _dwellTask{nullptr};
        EmbeddedIOServices::Task _igniteTask{nullptr};
        volatile tick_t _lastDwellTick = 0;
        volatile bool _dwelling = false;
        bool _previousSequential = false;

    public:
        explicit Operation_EngineScheduleIgnition(const Operation_EngineScheduleIgnitionConfig<Owner> &config) : _config(config) { }

        bool Initialize()
        {
            if (!_config.Output().Initialize()) return false;
            _dwellTask.CallBack = [this]() { this->Dwell(); };
            _igniteTask.CallBack = [this]() { this->Ignite(); };
            return true;
        }

        ~Operation_EngineScheduleIgnition()
        {
            if (!_dwellTask.CallBack) return;
            CancelTasks(*TimerService, &_dwellTask, &_igniteTask);
            if (_dwelling) Ignite();
        }

        Operation_EngineScheduleIgnition(const Operation_EngineScheduleIgnition &) = delete;
        Operation_EngineScheduleIgnition &operator=(const Operation_EngineScheduleIgnition &) = delete;

        std::tuple<tick_t, tick_t> Execute(EnginePosition enginePosition, bool enable,
            float ignitionDwell, float ignitionAdvance, float ignitionDwellMaxDeviation)
        {
            const tick_t ticksPerSecond = TimerService->GetTicksPerSecond();
            tick_t dwellTicks = static_cast<tick_t>(ignitionDwell * ticksPerSecond + 0.5f);
            if(dwellTicks == 0 && ignitionDwell > 0)
                dwellTicks = 1;

            if(enginePosition.Synced == false || !enable)
            {
                TimerService->UnScheduleTask(&_dwellTask);
                //if we are dwelling
                if(_dwelling)
                {
                    //and have no matching ignition event, schedule one
                    if(!_igniteTask.Scheduled)
                    {
                        const tick_t igniteAt = _lastDwellTick + dwellTicks;
                        TimerService->ScheduleTask(&_igniteTask, igniteAt);
                        _lastDwellTick = 0;
                    }

                    return std::tuple<tick_t, tick_t>(0, _igniteTask.ScheduledTick);
                }

                return std::tuple<tick_t, tick_t>(0, 0);
            }

            //if sequntial is changing then treat as a brand new dwell with no prior history
            if(_previousSequential != enginePosition.Sequential)
            {
                TimerService->UnScheduleTask(&_dwellTask);
                _lastDwellTick = 0;
                _previousSequential = enginePosition.Sequential;
            }

            const uint16_t cycleDegrees = enginePosition.Sequential? 720 : 360;
            const float ticksPerDegree = ticksPerSecond / enginePosition.PositionDot;
            const tick_t ticksPerCycle = static_cast<tick_t>(cycleDegrees * ticksPerDegree);
            const tick_t ticksPerCycleHalf = ticksPerCycle / 2;
            const tick_t maxDwellDeviationTicks = static_cast<tick_t>(ignitionDwellMaxDeviation * ticksPerSecond);

            float delta = _config.TDC - ignitionAdvance - enginePosition.Position;
            delta -= (static_cast<int16_t>(delta) / cycleDegrees) * cycleDegrees;
            if(delta < 0)
                delta += cycleDegrees;
            tick_t igniteAt = static_cast<tick_t>(ticksPerDegree * delta) + enginePosition.CalculatedTick - (ticksPerCycle << 1);
            tick_t dwellAt = igniteAt - dwellTicks;

            //check _lastDwellTick is within range and _dwellTask is not scheduled
            if( !_dwellTask.Scheduled &&
                (_lastDwellTick == 0 ||
                ITimerService::TickLessThanTick(_lastDwellTick + dwellTicks, enginePosition.CalculatedTick - (ticksPerCycleHalf * 3)) ||
                ITimerService::TickLessThanTick(enginePosition.CalculatedTick + (ticksPerCycleHalf * 3), _lastDwellTick)))
            {
                //if it is not within range, set it to what would be the previous dwell
                _lastDwellTick = dwellAt;
                while(ITimerService::TickLessThanEqualToTick(_lastDwellTick, enginePosition.CalculatedTick - ticksPerCycle))
                    _lastDwellTick += ticksPerCycle;
            }

            // if we aren't dwelling, schedule dwell
            const tick_t lastDwellTickBeforeDwellingCheck = _lastDwellTick;
            if(!_dwelling)
            {
                while(ITimerService::TickLessThanTick(dwellAt - ticksPerCycleHalf, lastDwellTickBeforeDwellingCheck))
                    dwellAt += ticksPerCycle;
                igniteAt = dwellAt + dwellTicks;

                //schedule dwell
                TimerService->ScheduleTask(&_dwellTask, dwellAt);
            }

            // if we are dwelling. schedule ignition and next dwell
            if(_dwelling)
            {
                //schedule ignition based off the last dwell tick
                while(ITimerService::TickLessThanTick(dwellAt + ticksPerCycleHalf, _lastDwellTick))
                    dwellAt += ticksPerCycle;
                igniteAt = dwellAt + dwellTicks;

                const tick_t minIgniteAt = _lastDwellTick + dwellTicks - maxDwellDeviationTicks;
                const tick_t maxIgniteAt = _lastDwellTick + dwellTicks + maxDwellDeviationTicks;
                if(ITimerService::TickLessThanTick(igniteAt, minIgniteAt))
                    igniteAt = minIgniteAt;
                else if(ITimerService::TickLessThanTick(maxIgniteAt, igniteAt))
                    igniteAt = maxIgniteAt;

                //schedule ignition
                TimerService->ScheduleTask(&_igniteTask, igniteAt);

                //schedule next dwell
                dwellAt += ticksPerCycle;
                TimerService->ScheduleTask(&_dwellTask, dwellAt);
            }
            //if we are not dwelling, just use the previously calculated ignition tick.
            else
            {
                TimerService->ScheduleTask(&_igniteTask, igniteAt);
            }

            //return the ticks of the dwell and ignition. for debugging purposes
            return std::tuple<tick_t, tick_t>(dwellAt, igniteAt);
        }

        void Dwell()
        {
            _config.Output().Execute(true);
            if(!_dwelling)
                _lastDwellTick = _dwellTask.ExecutedTick == 0? 1 : _dwellTask.ExecutedTick;
            _dwelling = true;
        }

        void Ignite()
        {
            _config.Output().Execute(false);
            _dwelling = false;
        }
    };
}
