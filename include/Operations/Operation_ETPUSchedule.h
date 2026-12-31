#pragma once

#include "Operation_EngineScheduleIgnition.h"
#include "Operation_EngineScheduleInjection.h"
#include "Operations/Operation_DigitalPinWrite.h"
#include <cmath>

namespace EFIGenie
{
    // Validate and initialize the embedded DigitalPinWrite
    // first. Acquire its physical channel once, then let hardware drive both
    // edges. The tune and the two operation signatures stay unchanged.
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

    public:
        bool Validate() const
        {
            if (!std::isfinite(_config.TDC)) return false;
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
            if (!Services::ETPUService->Acquire(channel, pin.Flags & 1)) return false;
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

        Result Cancel()
        {
            if (_tracking) Services::ETPUService->Cancel(_channel);
            _tracking = false;
            return {};
        }

        Result Schedule(const EnginePosition &position, bool enable, float width,
                        float angle, float deviation)
        {
            if (!enable || !position.Synced || !(position.PositionDot > 0) ||
                !(width > 0) || !(deviation >= 0)) return Cancel();

            const auto rate = Services::TimerService->GetTicksPerSecond();
            const float degrees = position.Sequential ? 720.f : 360.f;
            const float ticksPerDegree = rate / position.PositionDot;
            const float cycle = degrees * ticksPerDegree;
            const float duration = width * rate;
            const float tolerance = deviation * rate;
            float delta = _config.TDC - angle - position.Position;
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
            const auto capture = service.Captures(_channel);

            if constexpr (!Ignition)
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
                    _sequence = capture.Sequence;
                    return {now, 0};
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
                    (capture.Sequence == _sequence ? _pending : capture.On + period);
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
            if (!service.Schedule(_channel, capture.Sequence, {start, off, minimum, maximum, mode}))
                return Cancel();
            _tracking = true;
            _sequential = position.Sequential;
            _sequence = capture.Sequence;
            _pending = capture.Active() ? start + period : start;
            return {_pending, off};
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
