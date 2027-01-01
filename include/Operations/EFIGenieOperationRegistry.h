#pragma once

#include "Operations/OperationRegistry.h"
#include "Operations/EmbeddedIOOperationRegistry.h"
#include "Operations/ReluctorOperationRegistry.h"
#include "Operations/Operation_CylinderAirMass_SD.h"
#include "Operations/Operation_EngineCycleCounter.h"
#include "Operations/Operation_EngineInjectorPrime.h"
#include "Operations/Operation_EnginePosition.h"
#include "Operations/Operation_EngineParameters.h"
#include "Operations/Operation_EngineScheduleAngles.h"
#include "Operations/Operation_EngineScheduleIgnition.h"
#include "Operations/Operation_EngineScheduleInjection.h"
#include "Operations/Operation_ETPUSchedule.h"
#include "Operations/Operation_InjectorDeadTime.h"
#include "Operations/Operation_CreateOBD2PIDResponder.h"
#include "Operations/Operation_CreateUDSDIDResponder.h"
#include "Operations/Operation_RegisterPID.h"
#include "Operations/Operation_RegisterDID.h"

namespace EFIGenie
{
    template<class Services, class = void>
    inline constexpr bool HasETPU = false;

    template<class Services>
    inline constexpr bool HasETPU<Services, std::void_t<decltype(Services::ETPUService)>> =
        Services::ETPUService != nullptr;

    template<class Services>
    struct EFIGenieOperationRegistry
    {
        static constexpr auto Ignition()
        {
            using namespace OperationArchitecture;
            if constexpr (HasETPU<Services>) return Bind<Operation_ETPUScheduleIgnition<Services>>(40006);
            else return Bind<Operation_EngineScheduleIgnition, Services::TimerService, Services::Interpreter>(40006);
        }

        static constexpr auto Injection()
        {
            using namespace OperationArchitecture;
            if constexpr (HasETPU<Services>) return Bind<Operation_ETPUScheduleInjection<Services>>(40007);
            else return Bind<Operation_EngineScheduleInjection, Services::TimerService, Services::Interpreter>(40007);
        }

        static constexpr auto Operations()
        {
            using namespace OperationArchitecture;
            return MakeOperations(
                Bind<Operation_CylinderAirMass_SD>(40001),
                Bind<Operation_EngineInjectorPrime, Services::TimerService, Services::Interpreter>(40002),
                BindResource<Operation_EnginePosition>(40003, 0, Operation_EnginePosition::Create<true>),
                BindResource<Operation_EnginePosition>(40004, 0, Operation_EnginePosition::Create<false>),
                Bind<Operation_EngineParameters>(40005),
                Ignition(),
                Injection(),
                Bind<Operation_InjectorDeadTime>(40008),
                Bind<Operation_RegisterPID, Services::Interpreter, Services::Registry>(40009),
                Bind<Operation_RegisterDID, Services::Interpreter, Services::Registry>(40010),
                Bind<Operation_CreateOBD2PIDResponder, Services::Interpreter, Services::Registry>(40011),
                Bind<Operation_CreateUDSDIDResponder, Services::Interpreter, Services::Registry>(40012),
                Bind<Operation_EngineScheduleAngles, Services::TimerService, Services::Interpreter>(40013),
                Bind<Operation_EngineCycleCounter>(40014)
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
