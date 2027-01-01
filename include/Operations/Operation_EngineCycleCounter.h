#pragma once

#include "Operations/Operation_EnginePosition.h"
#include <cmath>
#include <tuple>

namespace EFIGenie
{
    struct Operation_EngineCycleCounter
    {
        uint32_t _revolutions = 0;
        EmbeddedIOServices::tick_t _tick = 0;
        float _phase = -1;

        std::tuple<uint32_t, uint32_t> Execute(EnginePosition position)
        {
            if (!position.Synced || !(position.PositionDot > 0) ||
                !std::isfinite(position.PositionDot) || !std::isfinite(position.Position))
            {
                _phase = -1;
                _revolutions = 0;
                return {};
            }

            // Compare crank phase so acquiring or losing the cam's 360-degree
            // phase bit cannot add a revolution. A decoder can return exactly 720.
            if (_phase < 0 || EmbeddedIOServices::ITimerService::TickLessThanTick(_tick, position.CalculatedTick))
            {
                _tick = position.CalculatedTick;
                float phase = position.Position;
                if (phase >= 360.f) phase -= 360.f;
                if (phase < 0 || phase >= 360.f)
                {
                    phase = std::fmod(phase, 360.f);
                    if (phase < 0) phase += 360.f;
                }

                // Sample more than twice per revolution. Keep the last forward
                // phase through backward corrections so a boundary fires once.
                const float delta = phase - _phase;
                if (_phase < 0 || (delta > 0 && delta <= 180.f)) _phase = phase;
                else if (delta <= -180.f)
                {
                    ++_revolutions;
                    _phase = phase;
                }
            }
            return {_revolutions, _revolutions / 2};
        }
    };
}
