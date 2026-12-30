#include "Operations/Operation_EnginePosition.h"
#include <tuple>

#ifndef OPERATION_ENGINEPARAMETERS_H
#define OPERATION_ENGINEPARAMETERS_H
namespace EFIGenie
{
	class Operation_EngineParameters
	{
	public:
		std::tuple<float, bool, bool> Execute(EnginePosition enginePosition);
	};
}
#endif
