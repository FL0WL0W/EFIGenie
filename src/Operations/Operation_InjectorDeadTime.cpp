#include "Operations/Operation_InjectorDeadTime.h"

using namespace OperationArchitecture;

#ifdef OPERATION_INJECTORDEADTIME_H
namespace EFIGenie
{

	float Operation_InjectorDeadTime::Execute(uint8_t squirtsPerCycle, float fuelMass, float injectorFlowRate, float injectorDeadTime)
	{
		float injectorFuelMass = fuelMass / squirtsPerCycle;

		if(injectorFuelMass < Configuration().MinInjectorFuelMass)
			injectorFuelMass = Configuration().MinInjectorFuelMass;

		return injectorFuelMass / injectorFlowRate + injectorDeadTime;
	}
}
#endif
