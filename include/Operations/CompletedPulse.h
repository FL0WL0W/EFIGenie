#pragma once

#include "ITimerService.h"
#include <atomic>
#include <tuple>

namespace EFIGenie
{
    // Only the timer callback publishes pulses. Keep the previous pair
    // readable even if a higher priority interrupt preempts publication.
    class CompletedPulse
    {
        using Tick = EmbeddedIOServices::tick_t;
        struct Pulse
        {
            std::atomic<Tick> On{0};
            std::atomic<Tick> Off{0};
        };

        Pulse _pulses[2]{};
        std::atomic<uint32_t> _published{0};
        Tick _start = 0;

    public:
        void Start(Tick tick) { _start = tick; }

        void Finish(Tick tick)
        {
            const auto next = _published.load(std::memory_order_relaxed) + 1;
            auto &pulse = _pulses[next & 1];
            pulse.On.store(_start, std::memory_order_relaxed);
            pulse.Off.store(tick, std::memory_order_relaxed);
            _published.store(next, std::memory_order_release);
        }

        std::tuple<Tick, Tick> Read() const
        {
            for (;;)
            {
                const auto sequence = _published.load(std::memory_order_acquire);
                const auto &pulse = _pulses[sequence & 1];
                const Tick on = pulse.On.load(std::memory_order_relaxed);
                const Tick off = pulse.Off.load(std::memory_order_relaxed);
                std::atomic_thread_fence(std::memory_order_acquire);
                if (_published.load(std::memory_order_relaxed) == sequence) return {on, off};
            }
        }
    };
}
