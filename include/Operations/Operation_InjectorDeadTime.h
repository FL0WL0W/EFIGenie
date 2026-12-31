#include "Operations/Binding.h"

#ifndef OPERATION_INJECTORDEADTIME_H
#define OPERATION_INJECTORDEADTIME_H
namespace EFIGenie
{
    struct Operation_InjectorDeadTimeConfig
    {
        float MinInjectorFuelMass;
    };

    class Operation_InjectorDeadTime
    {
    public:
        const Operation_InjectorDeadTimeConfig &_config;

        float Execute(uint8_t squirtsPerCycle, float fuelMass, float injectorFlowRate, float injectorDeadTime);
    };
}
#endif
