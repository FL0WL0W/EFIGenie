#pragma once

#include "Operations/CancelTasks.h"
#include "Operations/Operation_EnginePosition.h"
#include <atomic>
#include <cmath>

namespace EFIGenie
{
    // Bit 31 adds a float interval before the angles. Without it, existing
    // angle-only schedules keep their original configuration and behavior.
    template<const OperationArchitecture::Interpreter *Owner>
    struct Operation_EngineScheduleAnglesConfig
    {
        float AngularDeviation = 0.0f; // allowable error in crank degrees
        static constexpr uint32_t HasMaxInterval = 0x80000000u;
        uint32_t CountAndFlags;

        uint32_t Count() const { return CountAndFlags & ~HasMaxInterval; }
        size_t IntervalSize() const { return CountAndFlags & HasMaxInterval ? sizeof(float) : 0; }
        float MaxInterval() const { return IntervalSize() ? *OperationArchitecture::Data<float>(this) : 0.f; }
        const float *Angles() const { return OperationArchitecture::Data<float>(this, IntervalSize()); }

        float CycleAngle(size_t index) const
        {
            const float angle = Angles()[index];
            if (angle >= 0 && angle < 720.f) return angle;
            const float wrapped = std::fmod(angle, 720.f);
            return wrapped < 0 ? wrapped + 720.f : wrapped;
        }

        const OperationArchitecture::Instruction *ChildAddress() const
        {
            return OperationArchitecture::Data<OperationArchitecture::Instruction>(this, IntervalSize() + Count() * sizeof(float));
        }

        OperationArchitecture::Operation<Owner> Child() const { return {ChildAddress()}; }

        bool Validate(size_t size) const
        {
            const size_t minimum = sizeof(*this) + IntervalSize() + sizeof(OperationArchitecture::Instruction);
            if (size < minimum || !Count() || Count() > (size - minimum) / sizeof(float) ||
                !std::isfinite(MaxInterval()) || MaxInterval() < 0 ||
                !std::isfinite(AngularDeviation) || AngularDeviation < 0) return false;
            const auto child = Child();
            if (!child.Validate({0, 0}) ||
                sizeof(*this) + IntervalSize() + Count() * sizeof(float) + child.Address->Size() != size) return false;
            for (size_t i = 0; i < Count(); ++i)
            {
                if (!std::isfinite(Angles()[i])) return false;
                const float angle = CycleAngle(i);
                for (size_t j = 0; j < i; ++j)
                    if (angle == CycleAngle(j)) return false;
            }
            return true;
        }
    };

    template<EmbeddedIOServices::ITimerService *const &TimerService,
             OperationArchitecture::Interpreter *const &Owner>
    class Operation_EngineScheduleAngles
    {
    public:
        const Operation_EngineScheduleAnglesConfig<Owner> &_config;

    private:
        using Tick = EmbeddedIOServices::tick_t;
        using Timer = EmbeddedIOServices::ITimerService;

        struct Event
        {
            float Angle;
            std::atomic<Tick> Crossing{0};
            Tick Deadline;
            Tick LastCrossing;
            uint32_t CrankIndex;
            bool Fired;
            bool Pending;
        };

        Event *const _events;
        EmbeddedIOServices::Task _task{nullptr};

        // The foreground checks the predicted crossings before asking the timer
        // interrupt to apply a new position. Only the interrupt changes events.
        struct Reading
        {
            alignas(4) EnginePosition Position;
            Tick Received;
            Tick Delay;
            Tick Period = 0;
            float TicksPerDegree = 0;
            float ToleranceTicks = 0;

            float Degrees() const { return Position.Sequential ? 720.f : 360.f; }

            void Prepare(float deviation, Tick rate)
            {
                if (!Position.Synced || !(Position.PositionDot > 0) || !std::isfinite(Position.Position))
                    return;

                TicksPerDegree = rate / Position.PositionDot;
                const float cycle = Degrees() * TicksPerDegree;
                // Keep the cycle plus delay within the timer's signed comparison range.
                if (!(cycle >= 1 && cycle < 0x40000000u)) return;
                const Tick period = static_cast<Tick>(cycle + 0.5f);
                if (Received - Position.CalculatedTick >= period) return;

                Period = period;
                ToleranceTicks = deviation * TicksPerDegree;
                float &angle = Position.Position;
                if (angle < 0 || angle >= Degrees()) angle = std::fmod(angle, Degrees());
                if (angle < 0) angle += Degrees();
            }

            float Delta(float target) const
            {
                float delta = target - Position.Position;
                if (delta >= Degrees()) delta -= Degrees();
                if (delta < 0) delta += Degrees();
                return delta;
            }

            Tick Crossing(float delta) const
            {
                return Position.CalculatedTick + static_cast<Tick>(delta * TicksPerDegree + 0.5f);
            }

            bool WithinTolerance(Tick predicted, Tick scheduled) const
            {
                return std::fabs(static_cast<float>(static_cast<int32_t>(predicted - scheduled))) <= ToleranceTicks;
            }
        } _readings[2]{};
        std::atomic<unsigned> _published{0};
        std::atomic<bool> _allPending{false};
        unsigned _applied = 0;
        Tick _maxInterval = 0;
        Tick _nextSample = 0;
        bool _started = false;
        bool _tracking = false;
        bool _sequential = false;
        float _lastAngle = 0;

        bool CanKeepSchedule(const Reading &reading) const
        {
            if (!reading.Period || !_allPending.load(std::memory_order_acquire)) return false;
            for (size_t i = 0; i < _config.Count(); ++i)
            {
                const auto &event = _events[i];
                if (!reading.Position.Sequential && event.CrankIndex != i) continue;
                const Tick crossing = event.Crossing.load(std::memory_order_relaxed);
                if (Timer::TickLessThanEqualToTick(crossing, reading.Position.CalculatedTick)) continue;
                if (!reading.WithinTolerance(reading.Crossing(reading.Delta(event.Angle)), crossing))
                    return false;
            }
            return true;
        }

        void Update(const Reading &reading)
        {
            const auto &position = reading.Position;
            const Tick period = reading.Period;
            const Tick reference = position.CalculatedTick;
            const float degrees = reading.Degrees();
            const float angle = position.Position;
            float advance = angle - _lastAngle;
            if (advance < -degrees / 2) advance += degrees;
            if (advance > degrees / 2) advance -= degrees;
            const bool continuing = _tracking && _sequential == position.Sequential;
            // Angles 360 degrees apart have separate deadlines but share
            // firing history so changing sync mode cannot replay a crossing.
            const Tick halfRevolution = period / (position.Sequential ? 4 : 2);
            for (size_t i = 0; i < _config.Count(); ++i)
            {
                auto &event = _events[i];
                if (!position.Sequential && event.CrankIndex != i)
                {
                    event.Pending = false;
                    continue;
                }

                // Keep the original deadline during an in-progress delay,
                // even if the next angle uses a different offset or delay.
                auto &crank = _events[event.CrankIndex];
                const Tick scheduled = event.Crossing.load(std::memory_order_relaxed);
                if (continuing && event.Pending &&
                    Timer::TickLessThanEqualToTick(scheduled, reference)) continue;

                const float delta = reading.Delta(event.Angle);
                Tick crossing = reading.Crossing(delta);
                if (!continuing)
                {
                    // At acquisition, skip angles already missed by the caller.
                    if (!_tracking) crank.Fired = false;
                    if (Timer::TickLessThanTick(crossing + reading.Delay, reading.Received)) crossing += period;
                }
                else if (event.Pending)
                {
                    // Detect a crossing in degrees. A slowdown can move the
                    // predicted deadline by more than half a cycle.
                    if (advance > 0 && delta > degrees - advance) crossing -= period;
                    if (reading.WithinTolerance(crossing, scheduled)) crossing = scheduled;
                }
                if (crank.Fired && Timer::TickLessThanTick(crossing, crank.LastCrossing + halfRevolution))
                {
                    // A correction back across a fired angle must not repeat it.
                    crossing += period;
                }
                event.Crossing.store(crossing, std::memory_order_relaxed);
                event.Deadline = crossing + reading.Delay;
                event.Pending = true;
            }
            _lastAngle = angle;
            _sequential = position.Sequential;
        }

        void Service()
        {
            const auto published = _published.load(std::memory_order_acquire);
            if (published != _applied)
            {
                const auto &reading = _readings[published & 1];
                if (reading.Period) Update(reading);
                _tracking = reading.Period != 0;
                _allPending.store(_tracking, std::memory_order_release);
                _applied = published;
            }
            if (!_tracking && !_maxInterval) return;

            // Share one timer task across the whole list. A long list must
            // not fill the timer's bounded queue of schedule requests.
            const Tick now = TimerService->GetTick();
            Tick next = 0;
            bool found = false;
            bool sampled = false;
            for (size_t i = 0; _tracking && i < _config.Count(); ++i)
            {
                auto &event = _events[i];
                if (!event.Pending) continue;
                const Tick deadline = event.Deadline;
                if (Timer::TickLessThanEqualToTick(deadline, now))
                {
                    _allPending.store(false, std::memory_order_release);
                    event.Pending = false;
                    auto &crank = _events[event.CrankIndex];
                    crank.Fired = true;
                    crank.LastCrossing = event.Crossing.load(std::memory_order_relaxed);
                    _config.Child().Execute();
                    sampled = true;
                }
                else if (!found || Timer::TickLessThanTick(deadline, next))
                {
                    next = deadline;
                    found = true;
                }
            }
            // Real samples take precedence on a tie. A timeout never consumes
            // an angle or changes the history used to prevent duplicate firings.
            if (_maxInterval)
            {
                if (sampled || Timer::TickLessThanEqualToTick(_nextSample, now))
                {
                    if (!sampled) _config.Child().Execute();
                    _nextSample = now + _maxInterval;
                }
                if (!found || Timer::TickLessThanTick(_nextSample, next)) next = _nextSample;
                found = true;
            }
            if (found) TimerService->ScheduleTask(&_task, next);
        }

    public:
        bool Validate() const
        {
            if (!_events) return false;
            if (!_config.MaxInterval()) return true;
            const float ticks = _config.MaxInterval() * TimerService->GetTicksPerSecond();
            return ticks >= 1 && ticks < 2147483648.f;
        }

        static void *Create(OperationArchitecture::StateArena &arena, const void *data)
        {
            const auto &config = *static_cast<const Operation_EngineScheduleAnglesConfig<Owner> *>(data);
            auto *events = arena.Array<Event>(config.Count());
            return arena.Create<Operation_EngineScheduleAngles>(config, events);
        }

        Operation_EngineScheduleAngles(const Operation_EngineScheduleAnglesConfig<Owner> &config, Event *events) :
            _config(config), _events(events) { }

        bool Initialize()
        {
            if (!_config.Child().Initialize()) return false;
            for (size_t i = 0; i < _config.Count(); ++i)
            {
                auto &event = _events[i];
                event.CrankIndex = i;
                event.Angle = _config.CycleAngle(i);
                for (size_t j = 0; j < i; ++j)
                {
                    const auto difference = std::fabs(event.Angle - _events[j].Angle);
                    if (difference == 360.f) event.CrankIndex = j;
                }
            }
            _maxInterval = static_cast<Tick>(_config.MaxInterval() * TimerService->GetTicksPerSecond());
            _task.CallBack = [this] { Service(); };
            return true;
        }

        ~Operation_EngineScheduleAngles()
        {
            if (_task.CallBack) CancelTasks(*TimerService, &_task);
        }

        void Execute(EnginePosition position, float angularOffset, float delay)
        {
            // Shift the reference once, so a positive offset moves every target later.
            const auto rate = TimerService->GetTicksPerSecond();
            const float delayTicks = delay * rate;
            if (!std::isfinite(angularOffset) || !(delayTicks >= 0 && delayTicks < 0x40000000u))
                position.Synced = false;
            const Tick delayOffset = position.Synced ? static_cast<Tick>(delayTicks + 0.5f) : 0;
            position.Position -= angularOffset;

            const auto current = _published.load(std::memory_order_relaxed);
            const auto &previous = _readings[current & 1];
            const auto &last = previous.Position;
            const bool start = _maxInterval && !_started;
            if (!start && last.Synced == position.Synced && (!position.Synced ||
                (last.CalculatedTick == position.CalculatedTick && previous.Delay == delayOffset &&
                 last.Sequential == position.Sequential && last.Position == position.Position &&
                 last.PositionDot == position.PositionDot))) return;

            const Tick now = TimerService->GetTick();
            auto &reading = _readings[(current + 1) & 1];
            reading = {position, now, delayOffset};
            reading.Prepare(_config.AngularDeviation, rate);
            if (start)
            {
                // Wait until first execution so the child and its sources are initialized.
                _nextSample = reading.Period ? now + _maxInterval : now;
                _started = true;
            }
            if (position.Sequential == last.Sequential && previous.Delay == delayOffset &&
                CanKeepSchedule(reading)) return;

            _allPending.store(false, std::memory_order_release);
            _published.store(current + 1, std::memory_order_release);
            TimerService->ScheduleTask(&_task, now);
        }
    };
}
