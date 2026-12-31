#include "Operations/Operation_EnginePosition.h"

using namespace OperationArchitecture;
using namespace ReluctorOperations;

#ifdef OPERATION_ENGINEPOSITION_H
namespace EFIGenie
{
	Operation_EnginePosition::Operation_EnginePosition(const bool crankPriority) : _crankPriority(crankPriority)
	{ }

	EnginePosition Operation_EnginePosition::Execute(ReluctorResult crankPosition, ReluctorResult camPosition)
	{
		alignas(4) EnginePosition ret;
		ret.Synced = false;
		if(crankPosition.Synced)
		{
			bool camSynced = true;
			if(!camPosition.Synced)
				camSynced = false;
			//check for eroneous cam speed when crank has priority
			if(_crankPriority)
			{
				const float crankPositionDotOneThird = crankPosition.PositionDot / 3;
				const float crankPositionDotTwoThirds = crankPositionDotOneThird * 2;
				if(camPosition.PositionDot < crankPositionDotOneThird || camPosition.PositionDot > crankPositionDotTwoThirds)
					camSynced = false;
			}

			if(camSynced)
			{
				//we have both crank and cam
				//decide which one to use for scheduling.
				if(_crankPriority)
				{
					ret.Synced = true;
					ret.Position = crankPosition.Position;
					ret.PositionDot = crankPosition.PositionDot;
					// Choose the crank revolution nearest the cam on a 720-degree cycle.
					// When the crank wraps first, a difference near 720 is near zero.
					const float phase = camPosition.Position * 2.f - crankPosition.Position;
					if(phase < -180.f || (phase > 180.f && phase < 540.f))
						ret.Position += 360;
					ret.Sequential = true;
					ret.CalculatedTick = crankPosition.CalculatedTick;
				}
				else
				{
					//the crank reluctor is essential useless unless the cam sensor goes out of sync
					ret.Synced = true;
					ret.Position = camPosition.Position * 2;
					ret.PositionDot = camPosition.PositionDot * 2;
					ret.Sequential = true;
					ret.CalculatedTick = camPosition.CalculatedTick;
				}
			}
			else
			{
				//we only have the crank sensor
				ret.Synced = true;
				ret.Position = crankPosition.Position;
				ret.PositionDot = crankPosition.PositionDot;
				ret.Sequential = false;
				ret.CalculatedTick = crankPosition.CalculatedTick;
			}
		}
		else if(camPosition.Synced)
		{
			//we only have the cam sensor
			ret.Synced = true;
			ret.Position = camPosition.Position * 2;
			ret.PositionDot = camPosition.PositionDot * 2;
			ret.Sequential = true;
			ret.CalculatedTick = camPosition.CalculatedTick;
		}

		const rpm_t rpm = ret.GetRPM();
		if(rpm > 20000 || rpm < 2)
		{
			ret.Synced = false;
			ret.Position = 0;
			ret.PositionDot = 0;
			ret.Sequential = false;
		}
		_previousPreviousReluctorResult = _previousReluctorResult;
		_previousReluctorResult = ret;
		return ret;
	}
}
#endif
