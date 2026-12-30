#include "Operations/Operation_EngineParameters.h"

#ifdef OPERATION_ENGINEPARAMETERS_H
namespace EFIGenie
{
	std::tuple<float, bool, bool> Operation_EngineParameters::Execute(EnginePosition enginePosition)
	{
		return std::tuple<float, bool, bool>(enginePosition.GetRPM(), bool(enginePosition.Sequential), bool(enginePosition.Synced));
	}
}
#endif
