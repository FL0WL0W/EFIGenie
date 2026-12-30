#include "Operations/Operation_CylinderAirMass_SD.h"

using namespace OperationArchitecture;

#ifdef OPERATION_CYLINDERAIRMASS_SD_H
namespace EFIGenie
{

	float Operation_CylinderAirMass_SD::Execute(float cylinderAirTemperature, float manifoldAbsolutePresssure, float volumetricEfficieny)
	{
		//PV=nRT => n = PV/RT
		//R = 0.083144621 L bar/K mol

		const float n = (manifoldAbsolutePresssure * Configuration().CylinderVolume * volumetricEfficieny) / (0.083144621f * (cylinderAirTemperature + 273.15f));

		//the molecular weight of dry air is 28.9647 grams per mole.

		return n * 28.9647f;
	}
}
#endif
