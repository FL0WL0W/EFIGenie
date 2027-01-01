#include "Variable.h"
#include "VariableMap.h"
#include "ICommunicationService.h"
#include "CommunicationHandlers/CommunicationHandler_GetVariable.h"
#include "CommunicationHandler_Prefix.h"
#include "ITimerService.h"
#include <map>
#include <vector>
#include "CircularBuffer.h"

#ifndef COMMUNICATIONHANDLER_EFIGENIE_H
#define COMMUNICATIONHANDLER_EFIGENIE_H
#define METADATA_VARIABLEID 4294967295
namespace EFIGenie
{	
	typedef std::function<bool(void *destination, const void *data, size_t length)> communicationhandler_efigenie_write_t;
	typedef std::function<bool()> communicationhandler_quit_t;
	typedef std::function<bool()> communicationhandler_start_t;

	class CommunicationHandler_EFIGenie: public EmbeddedIOServices::CommunicationHandler_Prefix
	{
	protected:
		EmbeddedIOOperations::CommunicationHandler_GetVariable _getVariableHandler;
		struct SubscribedVariable
		{
			uint32_t Id;
			std::vector<uint8_t> LastValue;
		};

		enum class SubscriptionInterval : uint8_t
		{
			Hz0_5, Hz1, Hz2, Hz10, Hz20, Hz25, Hz30, Hz40,
			Hz50, Hz60, Hz75, Hz100, Hz150, Hz200, Hz250, Max
		};

		struct SubscriptionGroup
		{
			std::vector<SubscribedVariable> Variables;
			EmbeddedIOServices::tick_t IntervalTick = 0;
			EmbeddedIOServices::tick_t LastSentTick = 0;
			bool HasSent = false;
		};

		std::map<EmbeddedIOServices::ICommunicationService *, std::map<SubscriptionInterval, SubscriptionGroup>> _subscriptions;

		struct SubscriptionCommand
		{
			EmbeddedIOServices::ICommunicationService *SendService;
			SubscriptionInterval Interval;
			uint8_t Count;
			uint32_t *VariableIds;
		};

		EmbeddedIOServices::CircularBuffer<SubscriptionCommand, 8> _subscriptionCommands;
		SubscriptionCommand _pendingSubscriptionCommand{};
		uint8_t _pendingSubscriptionState = 0;
		EmbeddedIOServices::ITimerService *_timerService;
	public:
		CommunicationHandler_EFIGenie(OperationArchitecture::VariableMap *variableMap, 
			EmbeddedIOServices::ITimerService *timerService,
			communicationhandler_efigenie_write_t writeCallback, 
			communicationhandler_quit_t quitCallback, 
			communicationhandler_start_t startCallback,
			const void *config, size_t capacity, uint8_t target = 0);
		~CommunicationHandler_EFIGenie();
		CommunicationHandler_EFIGenie(const CommunicationHandler_EFIGenie &) = delete;
		CommunicationHandler_EFIGenie &operator=(const CommunicationHandler_EFIGenie &) = delete;

		void SendSubscriptions();
	};
}
#endif