#include "Operations/Binding.h"
#include "ReluctorResult.h"

#ifndef OPERATION_ENGINEPOSITION_H
#define OPERATION_ENGINEPOSITION_H
namespace EFIGenie
{
	// Keep the complete value inline in Variable. Align individual instances to four bytes.
#pragma pack(push, 1)
	struct EnginePosition : public ReluctorOperations::ReluctorResult
	{
		bool Sequential : 1;

		EnginePosition() : Sequential(false) {}
	};
#pragma pack(pop)
	static_assert(sizeof(EnginePosition) == 14);

	class Operation_EnginePosition
	{
	protected:
		alignas(4) EnginePosition _previousPreviousReluctorResult;
		alignas(4) EnginePosition _previousReluctorResult;
		const bool _crankPriority;
	public:
        template<bool CrankPriority>
        static void *Create(OperationArchitecture::StateArena &arena, const void *)
        {
            return arena.Create<Operation_EnginePosition>(CrankPriority);
        }

        Operation_EnginePosition(const bool crankPriority);

		EnginePosition Execute(ReluctorOperations::ReluctorResult crankPosition, ReluctorOperations::ReluctorResult camPosition);
	};
}
#endif
