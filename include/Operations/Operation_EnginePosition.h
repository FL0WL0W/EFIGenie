#include "Operations/Binding.h"
#include "ReluctorResult.h"

#ifndef OPERATION_ENGINEPOSITION_H
#define OPERATION_ENGINEPOSITION_H
namespace EFIGenie
{
	struct EnginePosition : public ReluctorOperations::ReluctorResult
	{
		bool Sequential : 1;

		EnginePosition() : Sequential(false) {}
	};

	class Operation_EnginePosition
	{
	protected:
		EnginePosition _previousPreviousReluctorResult;
		EnginePosition _previousReluctorResult;
		const bool _crankPriority;
	public:
        template<bool CrankPriority>
        static void *Create(const void *)
        {
            return new (std::nothrow) Operation_EnginePosition(CrankPriority);
        }

        Operation_EnginePosition(const bool crankPriority);

		EnginePosition Execute(ReluctorOperations::ReluctorResult crankPosition, ReluctorOperations::ReluctorResult camPosition);
	};
}
#endif
