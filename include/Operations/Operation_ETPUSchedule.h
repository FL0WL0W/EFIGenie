#pragma once

#include "Operation_EngineScheduleIgnition.h"
#include "Operation_EngineScheduleInjection.h"
#include "Operations/Operation_DigitalPinWrite.h"
#include <cmath>

namespace EFIGenie
{
    // Validate and initialize the embedded DigitalPinWrite
    // first. Acquire its physical channel once, then let hardware drive both
    // edges and any following pulses on that channel.
    template<class Services, class C>
    class ETPUScheduler
    {
    public:
        const C &_config;

        explicit ETPUScheduler(const C &config) : _config(config) { }

    private:
        using Output = EmbeddedIOOperations::Operation_DigitalPinWrite<Services::DigitalService>;
        using OutputConfig = OperationArchitecture::Binding::Config<Output>;
        using Service = std::remove_reference_t<decltype(*Services::ETPUService)>;
        using Mode = typename Service::Mode;
        static constexpr bool Ignition = std::is_same_v<C, Operation_EngineScheduleIgnitionConfig<Services::Interpreter>>;
        static constexpr uint16_t Invalid = 0xffff;
        uint16_t _channel = Invalid;
        bool _tracking = false;
        bool _sequential = false;
        uint32_t _sequence = 0;
        uint32_t _pending = 0;
        uint32_t _completedOn = 0;
        uint32_t _completedOff = 0;
        struct Depth
        {
            uint8_t Sequential;
            uint8_t Crank;
        };
        struct Empty {};
        [[no_unique_address]] std::conditional_t<Ignition, Empty, uint32_t> _injectionStart{};
        [[no_unique_address]] std::conditional_t<Ignition, Depth, Empty> _following{};

    public:
        bool Validate() const
        {
            if constexpr (Ignition)
            {
                if (_config.Count > 2 * Service::MaxFollowing) return false;
            }
            else if (!std::isfinite(_config.TDC)) return false;
            const auto output = _config.Output();
            const auto *op = output.Address;
            if (!Services::Interpreter->IsOperation(op, Output::Id) ||
                op->Size() != sizeof(OperationArchitecture::Instruction) + sizeof(OutputConfig)) return false;
            const auto &pin = *op->template Data<OutputConfig>();
            return !(pin.Flags & ~1u) && Services::ETPUChannel(pin.Pin) != Invalid;
        }

        bool Initialize()
        {
            const auto output = _config.Output();
            if (!output.Initialize()) return false;
            const auto &pin = *output.Address->template Data<OutputConfig>();
            const auto channel = Services::ETPUChannel(pin.Pin);
            unsigned capacity = 0;
            if constexpr (Ignition)
            {
                const unsigned sequential = _config.Following(true);
                const unsigned crank = _config.Following(false);
                capacity = sequential > crank ? sequential : crank;
                if (capacity > Service::MaxFollowing) return false;
                _following = {static_cast<uint8_t>(sequential), static_cast<uint8_t>(crank)};
            }
            if (!Services::ETPUService->Acquire(channel, pin.Flags & 1, capacity)) return false;
            _channel = channel;
            return true;
        }

        ~ETPUScheduler()
        {
            if (_channel != Invalid) Services::ETPUService->Release(_channel);
        }

    protected:
        using Tick = EmbeddedIOServices::tick_t;
        using Result = std::tuple<Tick, Tick>;

        void Cancel()
        {
            if (_tracking) Services::ETPUService->Cancel(_channel);
            _tracking = false;
        }

        Result Schedule(const EnginePosition &position, bool enable, float width,
                        float angle, float deviation)
        {
            const auto capture = Services::ETPUService->Captures(_channel);
            const bool changed = capture.Sequence != _sequence;
            // Cache expanded ticks only once. Re-expanding an old capture
            // after TCR1 wraps would make it look like another pulse.
            if ((capture.Sequence >> 1) != (_sequence >> 1))
            {
                if constexpr (Ignition) _completedOn = capture.CompletedOn;
                else
                {
                    // A continuous injection can outlast the hardware counter.
                    _completedOn = (_sequence & 1u) ? _injectionStart : capture.On;
                }
                _completedOff = capture.Off;
            }
            if constexpr (!Ignition)
                if (changed && capture.Active()) _injectionStart = capture.On;
            _sequence = capture.Sequence;
            Update(position, enable, width, angle, deviation, capture, changed);
            return {_completedOn, _completedOff};
        }

    private:
        void Update(const EnginePosition &position, bool enable, float width, float angle, float deviation,
                    const typename Service::Capture &capture, bool changed)
        {
            if (!enable || !position.Synced || !(position.PositionDot > 0) ||
                !(width > 0) || !(deviation >= 0)) return Cancel();

            const auto rate = Services::TimerService->GetTicksPerSecond();
            const float degrees = position.Sequential ? 720.f : 360.f;
            const float ticksPerDegree = rate / position.PositionDot;
            const float cycle = degrees * ticksPerDegree;
            const float duration = width * rate;
            const float tolerance = deviation * rate;
            float delta;
            if constexpr (Ignition) delta = _config.Angles()[0] - angle - position.Position;
            else delta = _config.TDC - angle - position.Position;
            if (!(cycle >= 1 && cycle < 0x40000000u && duration + tolerance < 0x40000000u) ||
                !std::isfinite(delta)) return Cancel();

            const Tick period = static_cast<Tick>(cycle);
            const Tick half = period / 2;
            const Tick pulse = duration < 1 ? 1 : static_cast<Tick>(duration + 0.5f);
            const Tick limit = static_cast<Tick>(tolerance);
            const Tick minimum = limit < pulse ? pulse - limit : 1;
            const Tick maximum = pulse + limit;
            const Tick now = position.CalculatedTick;
            auto &service = *Services::ETPUService;

            if constexpr (Ignition)
            {
                if (_config.Count > 1)
                {
                    const Tick current = Services::TimerService->GetTick();
                    if (current - now >= period) return Cancel();
                    IgnitionTiming timing{_config.Angles(), _config.Count, now, position.Position + angle,
                        degrees, ticksPerDegree, period, pulse, minimum, maximum};
                    timing.Normalize();
                    Tick on;
                    Tick off;
                    if (capture.Active())
                    {
                        on = capture.On;
                        off = timing.ActiveSpark(on);
                    }
                    else timing.Next(current, on, off);

                    typename Service::Edges next[Service::MaxFollowing];
                    const unsigned count = position.Sequential ? _following.Sequential : _following.Crank;
                    Tick previous = off;
                    for (unsigned i = 0; i < count; ++i)
                    {
                        timing.Next(previous + 1, next[i].On, next[i].Off);
                        previous = next[i].Off;
                    }
                    if (!service.Schedule(_channel, capture.Sequence,
                        {on, off, minimum, maximum, Mode::PreciseTimestamp}, next, count)) return Cancel();
                    _tracking = true;
                    return;
                }
            }
            else
            {
                // Renew a finite deadline at continuous duty. If the loop
                // stops, the channel still closes without a CPU interrupt.
                if (pulse >= period)
                {
                    const auto mode = capture.Active() ? Mode::RefreshDeadline : Mode::ConstantPulseWidth;
                    if (!service.Schedule(_channel, capture.Sequence, {now, now + period, period, period, mode}))
                        return Cancel();
                    _tracking = true;
                    _sequential = position.Sequential;
                    _pending = now;
                    return;
                }
            }

            if (delta < -degrees || delta >= degrees) delta = std::fmod(delta, degrees);
            if (delta < 0) delta += degrees;
            Tick start = now + static_cast<Tick>(delta * ticksPerDegree);
            if constexpr (Ignition) start -= pulse;
            else start -= (pulse * _config.InjectAt) / 2;

            // Pick the occurrence nearest the pending compare. If a complete
            // pulse went by between calls, advance from its captured start.
            // All differences are signed modular timer differences.
            if (capture.Active() || (_tracking && _sequential == position.Sequential))
            {
                const Tick reference = capture.Active() ? capture.On :
                    (changed ? capture.On + period : _pending);
                const auto error = static_cast<int32_t>(start - reference);
                if (error > static_cast<int32_t>(half))
                    start -= ((Tick(error) + half) / period) * period;
                else if (error < -static_cast<int32_t>(half))
                    start += ((Tick(0) - Tick(error) + half) / period) * period;
            }
            else if (static_cast<int32_t>(start - now) < 0)
            {
                start += ((now - start + period - 1) / period) * period;
            }

            Tick off = start + pulse;
            if (capture.Active())
            {
                if constexpr (Ignition)
                {
                    const auto elapsed = static_cast<int32_t>(off - capture.On);
                    if (elapsed < static_cast<int32_t>(minimum)) off = capture.On + minimum;
                    if (elapsed > static_cast<int32_t>(maximum)) off = capture.On + maximum;
                }
                else off = capture.On + pulse;
                start = capture.On;
            }

            const auto mode = Ignition ? Mode::PreciseTimestamp : Mode::ConstantPulseWidth;
            const typename Service::Pulse request{start, off, minimum, maximum, mode};
            if constexpr (Ignition)
            {
                const typename Service::Edges next{off + period - pulse, off + period};
                if (!service.Schedule(_channel, capture.Sequence, request, &next, period > pulse ? 1 : 0))
                    return Cancel();
            }
            else if (!service.Schedule(_channel, capture.Sequence, request)) return Cancel();
            _tracking = true;
            _sequential = position.Sequential;
            _pending = capture.Active() ? start + period : start;
        }
    };

    template<class Services>
    struct Operation_ETPUScheduleIgnition : ETPUScheduler<Services, Operation_EngineScheduleIgnitionConfig<Services::Interpreter>>
    {
        using ETPUScheduler<Services, Operation_EngineScheduleIgnitionConfig<Services::Interpreter>>::ETPUScheduler;

        std::tuple<uint32_t, uint32_t> Execute(EnginePosition position, bool enable,
            float dwell, float advance, float deviation)
        {
            return this->Schedule(position, enable, dwell, advance, deviation);
        }
    };

    template<class Services>
    struct Operation_ETPUScheduleInjection : ETPUScheduler<Services, Operation_EngineScheduleInjectionConfig<Services::Interpreter>>
    {
        using ETPUScheduler<Services, Operation_EngineScheduleInjectionConfig<Services::Interpreter>>::ETPUScheduler;

        std::tuple<uint32_t, uint32_t> Execute(EnginePosition position, bool enable,
            float width, float angle)
        {
            return this->Schedule(position, enable, width, angle, 0);
        }
    };
}
