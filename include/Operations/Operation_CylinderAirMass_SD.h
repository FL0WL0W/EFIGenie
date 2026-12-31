#include "Operations/Binding.h"

#ifndef OPERATION_CYLINDERAIRMASS_SD_H
#define OPERATION_CYLINDERAIRMASS_SD_H
namespace EFIGenie
{
    struct Operation_CylinderAirMass_SDConfig
    {
        float CylinderVolume;
    };

    class Operation_CylinderAirMass_SD
    {
    public:
        const Operation_CylinderAirMass_SDConfig &_config;

        float Execute(float cylinderAirTemperature, float manifoldAbsolutePressure, float VolumetricEfficiency);
    };
}
#endif
