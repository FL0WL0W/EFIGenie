#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/CompletedPulse.h"
#include "Operations/Binding.h"
#include "Operation_EnginePosition.h"
#include <cmath>
#include <cstdlib>
#include <tuple>

namespace EFIGenie
{
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_EngineScheduleIgnitionConfig
    {
        uint32_t Count;

        const float *Angles() const { return OperationArchitecture::Data<float>(this); }

        // Maximum events in one revolution, excluding the pulse at the
        // far endpoint. With crank sync, coincident phases fire only once.
        unsigned Following(bool sequential) const
        {
            const auto angles = Angles();
            if (!sequential)
            {
                unsigned phases = Count;
                for (unsigned i = 0; i < Count && angles[i] < 360.f; ++i)
                    for (unsigned j = i + 1; j < Count; ++j)
                        if (angles[j] == angles[i] + 360.f)
                        {
                            --phases;
                            break;
                        }
                return phases;
            }

            unsigned maximum = 0;
            for (unsigned i = 0; i < Count; ++i)
            {
                unsigned events = 0;
                for (unsigned j = i; j < Count && angles[j] < angles[i] + 360.f; ++j) ++events;
                for (unsigned j = 0; j < i && angles[j] + 360.f < angles[i]; ++j) ++events;
                if (events > maximum) maximum = events;
            }
            return maximum;
        }

        OperationArchitecture::Operation<Owner> Output() const
        {
            return {OperationArchitecture::Data<OperationArchitecture::Instruction>(this, Count * sizeof(float))};
        }

        bool Validate(size_t size) const
        {
            constexpr size_t minimum = sizeof(*this) + sizeof(OperationArchitecture::Instruction);
            if (!Count || size < minimum || Count > (size - minimum) / sizeof(float)) return false;
            const auto angles = Angles();
            for (uint32_t i = 0; i < Count; ++i)
            {
                if (!(angles[i] >= 0 && angles[i] < 720.f)) return false;
                if (i && angles[i] <= angles[i - 1]) return false;
            }
            const auto child = Output();
            return child.Validate({0, 1}) &&
                sizeof(*this) + Count * sizeof(float) + child.Address->Size() == size;
        }
    };

    // A shared coil has one pair of edges in progress. Project every TDC
    // from the same position reading so an uneven firing order does not
    // accumulate rounding errors between pulses.
    struct IgnitionTiming
    {
        using Tick = EmbeddedIOServices::tick_t;
        const float *Angles;
        unsigned Count;
        Tick CalculatedTick;
        float Position;
        float Degrees;
        float TicksPerDegree;
        Tick Period;
        Tick Width;
        Tick Minimum;
        Tick Maximum;

        void Normalize()
        {
            if (Position < 0 || Position >= Degrees) Position = std::fmod(Position, Degrees);
            if (Position < 0) Position += Degrees;
        }

        Tick Spark(Tick reference, bool nearest) const
        {
            const auto elapsed = static_cast<int32_t>(reference - CalculatedTick);
            const auto phase = elapsed % static_cast<int32_t>(Period);
            int32_t best = Period;
            for (unsigned i = 0; i < Count; ++i)
            {
                float angle = Angles[i];
                if (Degrees == 360.f && angle >= 360.f) angle -= 360.f;
                float delta = angle - Position;
                if (delta < 0) delta += Degrees;
                int32_t offset = static_cast<int32_t>(delta * TicksPerDegree) - phase;
                if (offset < 0) offset += static_cast<int32_t>(Period);
                if (offset >= static_cast<int32_t>(Period)) offset -= static_cast<int32_t>(Period);
                if (nearest && offset > static_cast<int32_t>(Period / 2)) offset -= static_cast<int32_t>(Period);
                if (std::abs(offset) < std::abs(best)) best = offset;
            }
            return reference + best;
        }

        // Once a dwell has started, keep its spark near the intended end.
        // A fresh reading may move it only within the actual dwell limits.
        Tick ActiveSpark(Tick on) const
        {
            const Tick off = Spark(on + Width, true);
            const auto width = static_cast<int32_t>(off - on);
            if (width < static_cast<int32_t>(Minimum)) return on + Minimum;
            if (width > static_cast<int32_t>(Maximum)) return on + Maximum;
            return off;
        }

        void Next(Tick earliest, Tick &on, Tick &off) const
        {
            off = Spark(earliest + Minimum, false);
            on = off - earliest < Width ? earliest : off - Width;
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

        CompletedPulse _completed;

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
            Schedule(enginePosition, enable, ignitionDwell, ignitionAdvance, ignitionDwellMaxDeviation);
            return _completed.Read();
        }

        std::tuple<tick_t, tick_t> Schedule(const EnginePosition &enginePosition, bool enable,
            float ignitionDwell, float ignitionAdvance, float ignitionDwellMaxDeviation)
        {
            const tick_t ticksPerSecond = TimerService->GetTicksPerSecond();
            if (_config.Count > 1)
                return ScheduleShared(enginePosition, enable, ignitionDwell, ignitionAdvance,
                                      ignitionDwellMaxDeviation, ticksPerSecond);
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

            float delta = _config.Angles()[0] - ignitionAdvance - enginePosition.Position;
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

        std::tuple<tick_t, tick_t> ScheduleShared(const EnginePosition &position, bool enable,
            float dwell, float advance, float deviation, tick_t rate)
        {
            const float degrees = position.Sequential ? 720.f : 360.f;
            const float scale = position.PositionDot > 0 ? rate / position.PositionDot : 0;
            const float cycle = degrees * scale;
            const float width = dwell * rate;
            const float tolerance = deviation * rate;
            const tick_t now = TimerService->GetTick();
            if (!position.Synced || !enable || !std::isfinite(position.Position + advance) ||
                !(cycle >= 1 && cycle < 0x40000000u && width > 0 && tolerance >= 0 &&
                  width + tolerance < 0x40000000u && now - position.CalculatedTick < cycle))
            {
                TimerService->UnScheduleTask(&_dwellTask);
                // A queued dwell may already be starting. Keep its closing edge.
                return {};
            }

            const tick_t pulse = width < 1 ? 1 : static_cast<tick_t>(width + 0.5f);
            const tick_t limit = static_cast<tick_t>(tolerance);
            IgnitionTiming timing{_config.Angles(), _config.Count, position.CalculatedTick,
                position.Position + advance, degrees, scale, static_cast<tick_t>(cycle),
                pulse, limit < pulse ? pulse - limit : 1, pulse + limit};
            timing.Normalize();
            tick_t on;
            tick_t off;
            if (_dwelling)
            {
                off = timing.ActiveSpark(_lastDwellTick);
                TimerService->ScheduleTask(&_igniteTask, off);
                return {0, off};
            }

            timing.Next(now, on, off);
            // Arm the closing edge first. Never start a second dwell while
            // this coil is active, even when a loop spans a timer interrupt.
            if (_dwellTask.Scheduled)
            {
                if (_dwellTask.ScheduledTick == on && _igniteTask.ScheduledTick == off) return {on, off};
                TimerService->UnScheduleTask(&_dwellTask);
            }
            if (_dwelling) return {0, _igniteTask.ScheduledTick};
            TimerService->ScheduleTask(&_igniteTask, off);
            TimerService->ScheduleTask(&_dwellTask, on);
            return {on, off};
        }

        void Dwell()
        {
            if (_config.Count > 1 && (_dwelling || !_igniteTask.Scheduled ||
                !ITimerService::TickLessThanTick(_dwellTask.ExecutedTick, _igniteTask.ScheduledTick))) return;
            _config.Output().Execute(true);
            if(!_dwelling)
            {
                _completed.Start(_dwellTask.ExecutedTick);
                _lastDwellTick = _dwellTask.ExecutedTick == 0? 1 : _dwellTask.ExecutedTick;
            }
            _dwelling = true;
        }

        void Ignite()
        {
            _config.Output().Execute(false);
            if (_dwelling) _completed.Finish(_igniteTask.ExecutedTick);
            _dwelling = false;
        }
    };
}
