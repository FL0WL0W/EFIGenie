#pragma once

#include "Operations/OperationRegistry.h"
#include "Operations/EmbeddedIOOperationRegistry.h"
#include "Operations/ReluctorOperationRegistry.h"
#include "Operations/Operation_CylinderAirMass_SD.h"
#include "Operations/Operation_EngineInjectorPrime.h"
#include "Operations/Operation_EnginePosition.h"
#include "Operations/Operation_EngineParameters.h"
#include "Operations/Operation_EngineScheduleIgnition.h"
#include "Operations/Operation_EngineScheduleInjection.h"
#include "Operations/Operation_InjectorDeadTime.h"
#include "Operations/Operation_CreateOBD2PIDResponder.h"
#include "Operations/Operation_CreateUDSDIDResponder.h"
#include "Operations/Operation_RegisterPID.h"
#include "Operations/Operation_RegisterDID.h"

namespace EFIGenie
{
    template<class Services>
    struct EFIGenieOperationRegistry
    {
        static constexpr auto Operations()
        {
            using namespace OperationArchitecture;
            return MakeOperations(
                Bind<Operation_CylinderAirMass_SD>(40001),
                Bind<Operation_EngineInjectorPrime, Services::TimerService, Services::Interpreter>(40002),
                BindResource<Operation_EnginePosition>(40003, 0, Operation_EnginePosition::Create<true>),
                BindResource<Operation_EnginePosition>(40004, 0, Operation_EnginePosition::Create<false>),
                Bind<Operation_EngineParameters>(40005),
                Bind<Operation_EngineScheduleIgnition, Services::TimerService, Services::Interpreter>(40006),
                Bind<Operation_EngineScheduleInjection, Services::TimerService, Services::Interpreter>(40007),
                Bind<Operation_InjectorDeadTime>(40008),
                Bind<Operation_RegisterPID, Services::Interpreter, Services::Registry>(40009),
                Bind<Operation_RegisterDID, Services::Interpreter, Services::Registry>(40010),
                Bind<Operation_CreateOBD2PIDResponder, Services::Interpreter, Services::Registry>(40011),
                Bind<Operation_CreateUDSDIDResponder, Services::Interpreter, Services::Registry>(40012)
            );
        }

        template<OperationArchitecture::VariableMap *Variables>
        static constexpr auto Entries = OperationArchitecture::CombineOperations(
            OperationArchitecture::CoreOperations<Variables, Services::Interpreter>,
            EmbeddedIOOperations::IO::Operations<Services>(),
            ReluctorOperations::ReluctorOperationsTable,
            Operations());
    };
}
