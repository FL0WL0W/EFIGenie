#include "Config.h"
#include "CommunicationHandlers/CommunicationHandler_EFIGenie.h"
#include "CommunicationServiceShim.h"
#include "ITimerService.h"
#include <vector>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace EmbeddedIOServices;
using namespace EmbeddedIOOperations;
using namespace OperationArchitecture;

#ifdef COMMUNICATIONHANDLER_EFIGENIE_H
namespace EFIGenie
{	
	CommunicationHandler_EFIGenie::CommunicationHandler_EFIGenie(VariableMap *variableMap, 
		ITimerService *timerService,
		communicationhandler_efigenie_write_t writeCallback, 
		communicationhandler_quit_t quitCallback, 
		communicationhandler_start_t startCallback,
		const void *config, size_t capacity, uint8_t target) :
		_getVariableHandler(variableMap),
		_timerService(timerService)
	{
		//Get Variable
    	RegisterReceiveCallBack([this](ICommunicationService *sendService, const void *data, size_t length){ return _getVariableHandler.Receive(sendService, data, length);}, "g", 1);

		//Subscribe to Variables
    	RegisterReceiveCallBack([this](ICommunicationService *sendService, const void *data, size_t length){ 
			const size_t headerSize = 2;
			if(length < headerSize)
				return static_cast<size_t>(0);

			const auto *bytes = static_cast<const uint8_t *>(data);
			const uint8_t count = bytes[0];
			const size_t requestSize = headerSize + count * sizeof(uint32_t);
			if(length < requestSize)
				return static_cast<size_t>(0);

			const char nack[1] = {21};
			if(bytes[1] > static_cast<uint8_t>(SubscriptionInterval::Max))
			{
				sendService->Send(nack, sizeof(nack));
				return requestSize;
			}

			SubscriptionCommand subscription{sendService, static_cast<SubscriptionInterval>(bytes[1]), count, nullptr};
			if(count != 0)
			{
				const size_t idsSize = count * sizeof(uint32_t);
				subscription.VariableIds = static_cast<uint32_t *>(std::malloc(idsSize));
				if(subscription.VariableIds == nullptr)
				{
					sendService->Send(nack, sizeof(nack));
					return requestSize;
				}
				std::memcpy(subscription.VariableIds, bytes + headerSize, idsSize);
			}

			// The queue owns the allocation after a successful push.
			if(!_subscriptionCommands.Push(subscription, 1))
			{
				std::free(subscription.VariableIds);
				sendService->Send(nack, sizeof(nack));
			}

			return requestSize;
		}, "d", 1, false);

		//Unsubscribe from an interval
		RegisterReceiveCallBack([this](ICommunicationService *sendService, const void *data, size_t length){
			if(length < 1)
				return static_cast<size_t>(0);

			const uint8_t interval = *static_cast<const uint8_t *>(data);
			const char nack[1] = {21};
			if(interval > static_cast<uint8_t>(SubscriptionInterval::Max))
			{
				sendService->Send(nack, sizeof(nack));
				return static_cast<size_t>(1);
			}

			SubscriptionCommand subscription{sendService, static_cast<SubscriptionInterval>(interval), 0, nullptr};
			if(!_subscriptionCommands.Push(subscription, 2))
				sendService->Send(nack, sizeof(nack));

			return static_cast<size_t>(1);
		}, "e", 1, false);

		//Read
		RegisterReceiveCallBack([](ICommunicationService *sendService, const void *data, size_t length)
		{ 
			const size_t minDataSize = sizeof(void *) + sizeof(size_t);
			if(length < minDataSize)
				return static_cast<size_t>(0);

			const void *readData = *reinterpret_cast<void * const *>(data);
			const size_t readDataLength = *reinterpret_cast<const size_t *>(reinterpret_cast<const uint8_t *>(data) + sizeof(void *));
			if(sendService->Ready())
				sendService->Send(readData, readDataLength);

			return minDataSize;
		}, "r", 1);

		//Write
		RegisterReceiveCallBack([writeCallback](ICommunicationService *sendService, const void *data, size_t length)
		{ 
			const char ack[1] = {6};
			const char nack[1] = {21};

			const size_t minDataSize = sizeof(void *) + sizeof(size_t);
			if(length < minDataSize)
				return static_cast<size_t>(0);

			void *writeDataDest = *reinterpret_cast<void * const *>(data);
			const size_t writeDataLength = *reinterpret_cast<const size_t *>(reinterpret_cast<const uint8_t *>(data) + sizeof(void *));
			const void *writeData = reinterpret_cast<const void *>(reinterpret_cast<const uint8_t *>(data) + sizeof(void *) + sizeof(size_t));

			if(length < minDataSize + writeDataLength)
				return static_cast<size_t>(0);

			const bool success = writeCallback(writeDataDest, writeData, writeDataLength);
			if(sendService->Ready())
			{
				if(success)
					sendService->Send(ack, sizeof(ack));
				else
					sendService->Send(nack, sizeof(nack));
			}

			return minDataSize + writeDataLength;
		}, "w", 1);

		//quit
		RegisterReceiveCallBack([quitCallback](ICommunicationService *sendService, const void *data, size_t length)
		{ 
			const char ack[1] = {6};
			const char nack[1] = {21};
			
			const bool success = quitCallback();
			if(sendService->Ready())
			{
				if(success)
					sendService->Send(ack, sizeof(ack));
				else
					sendService->Send(nack, sizeof(nack));
			}

			return static_cast<size_t>(0);
		}, "q", 1, true, false);

		//start
		RegisterReceiveCallBack([startCallback](ICommunicationService *sendService, const void *data, size_t length)
		{ 
			const char ack[1] = {6};
			const char nack[1] = {21};
			
			const bool success = startCallback();
			if(sendService->Ready())
			{
				if(success)
					sendService->Send(ack, sizeof(ack));
				else
					sendService->Send(nack, sizeof(nack));
			}
				
			return static_cast<size_t>(0);
		}, "s", 1, true, false);

		// Variable metadata is transferred in 64-byte pages.
		RegisterReceiveCallBack([config, capacity, target](ICommunicationService *sendService, const void *data, size_t length)
		{
			if (length < sizeof(uint32_t)) return size_t{0};
			if (!sendService->Ready()) return sizeof(uint32_t);
			uint32_t page;
			std::memcpy(&page, data, sizeof(page));
			const auto *header = ConfigHeader::ReadLayout(config, capacity, target);
			uint8_t buffer[64]{};
			if (header && capacity - header->TotalBytes() >= 2 * sizeof(uint32_t))
			{
				const auto *metadata = static_cast<const uint8_t *>(config) + header->TotalBytes();
				uint32_t bytes;
				std::memcpy(&bytes, metadata, sizeof(bytes));
				if (bytes <= capacity - header->TotalBytes() - 2 * sizeof(uint32_t) &&
					page <= (bytes + sizeof(uint32_t) - 1) / sizeof(buffer))
				{
					const size_t offset = page * sizeof(buffer);
					const size_t remaining = bytes + sizeof(uint32_t) - offset;
					std::memcpy(buffer, metadata + offset, remaining < sizeof(buffer) ? remaining : sizeof(buffer));
				}
			}
			sendService->Send(buffer, sizeof(buffer));
			return sizeof(uint32_t);
		}, "m", 1);

		//config location
		RegisterReceiveCallBack([config](ICommunicationService *sendService, const void *data, size_t length)
		{ 
			size_t configLocation[1] = { reinterpret_cast<size_t>(config) };
			if(sendService->Ready())
				sendService->Send(configLocation, sizeof(configLocation));
			
			return static_cast<size_t>(0);
		}, "c", 1, true, false);
	}

	CommunicationHandler_EFIGenie::~CommunicationHandler_EFIGenie() {
		if(_pendingSubscriptionState != 0)
			std::free(_pendingSubscriptionCommand.VariableIds);
		SubscriptionCommand subscription;
		while(_subscriptionCommands.Pop(subscription) != 0)
			std::free(subscription.VariableIds);
	}

	void CommunicationHandler_EFIGenie::SendSubscriptions() {

		// Defer acknowledgment until any previous ISO-TP response has completed.
		while(true)
		{
			if(_pendingSubscriptionState == 0)
				_pendingSubscriptionState = _subscriptionCommands.Pop(_pendingSubscriptionCommand);
			if(_pendingSubscriptionState == 0 || !_pendingSubscriptionCommand.SendService->Ready())
				break;

			const uint8_t state = _pendingSubscriptionState;
			SubscriptionCommand subscription = _pendingSubscriptionCommand;
			_pendingSubscriptionState = 0;
			std::unique_ptr<uint32_t, decltype(&std::free)> variableIds(subscription.VariableIds, &std::free);
			if(state == 1)
			{
				auto &groups = _subscriptions[subscription.SendService];
				auto &group = groups[subscription.Interval];
				group = SubscriptionGroup{};
				// The only fractional frequency is 0.5 Hz.
				static constexpr uint16_t frequencies[] = {0, 1, 2, 10, 20, 25, 30, 40, 50, 60, 75, 100, 150, 200, 250, 0};
				const auto interval = static_cast<uint8_t>(subscription.Interval);
				if(subscription.Interval == SubscriptionInterval::Hz0_5)
					group.IntervalTick = _timerService->GetTicksPerSecond() * 2;
				else if(subscription.Interval != SubscriptionInterval::Max)
					group.IntervalTick = _timerService->GetTicksPerSecond() / frequencies[interval];
				group.Variables.reserve(subscription.Count);
				for(size_t i = 0; i < subscription.Count; ++i)
					group.Variables.push_back({subscription.VariableIds[i], {}});
				if(group.Variables.empty())
					groups.erase(subscription.Interval);
				const char ack[2] = {'d', 6};
				subscription.SendService->Send(ack, sizeof(ack));
			}
			else if(state == 2)
			{
				auto &groups = _subscriptions[subscription.SendService];
				groups.erase(subscription.Interval);
				const char ack[2] = {'e', 6};
				subscription.SendService->Send(ack, sizeof(ack));
			}
		}

		for(auto &serviceSubscriptionsPair : _subscriptions)
		{
			auto *sendService = serviceSubscriptionsPair.first;
			if(!sendService->Ready() || (_pendingSubscriptionState != 0 && _pendingSubscriptionCommand.SendService == sendService))
				continue;

			const tick_t currentTick = _timerService->GetTick();
			auto &groups = serviceSubscriptionsPair.second;
			auto due = groups.end();
			for(auto it = groups.begin(); it != groups.end(); ++it)
			{
				const auto &group = it->second;
				if(group.HasSent && ITimerService::TickLessThanTick(currentTick, group.LastSentTick + group.IntervalTick))
					continue;

				// Serve the oldest due group first so Max cannot starve other rates.
				if(due == groups.end() || !group.HasSent ||
					(due->second.HasSent && currentTick - group.LastSentTick > currentTick - due->second.LastSentTick))
					due = it;
			}
			if(due == groups.end())
				continue;

			auto &group = due->second;
			const size_t maskOffset = 2 + sizeof(currentTick);
			// The interval occupies bits 0-3. Variable zero occupies bit 4.
			const size_t typeBitOffset = 4 + group.Variables.size();
			const size_t reservedHeaderSize = maskOffset + (typeBitOffset + group.Variables.size() + 7) / 8;
			std::vector<uint8_t> buffer(reservedHeaderSize, 0);
			buffer[0] = 'd';
			buffer[1] = 2;
			std::memcpy(buffer.data() + 2, &currentTick, sizeof(currentTick));
			buffer[maskOffset] = static_cast<uint8_t>(due->first);

			std::vector<std::pair<SubscribedVariable *, std::vector<uint8_t>>> changed;
			std::vector<uint8_t> value;
			CommunicationServiceShim shim([&](const void *data, size_t length)
			{
				const auto *bytes = static_cast<const uint8_t *>(data);
				value.assign(bytes, bytes + length);
			});

			size_t bitIndex = 4;
			for(auto &variable : group.Variables)
			{
				value.clear();
				_getVariableHandler.Receive(&shim, &variable.Id, sizeof(variable.Id));
				if(value != variable.LastValue)
				{
					buffer[maskOffset + bitIndex / 8] |= (1U << (bitIndex % 8));
					// Type bits follow only the values present in this frame.
					const size_t typeBit = typeBitOffset + changed.size();
					const bool typeChanged = variable.LastValue.empty() || value[0] != variable.LastValue[0];
					if(typeChanged)
						buffer[maskOffset + typeBit / 8] |= (1U << (typeBit % 8));
					buffer.insert(buffer.end(), value.begin() + (typeChanged ? 0 : 1), value.end());
					changed.emplace_back(&variable, value);
				}
				++bitIndex;
			}

			if(!sendService->Ready())
				continue;

			const size_t headerSize = maskOffset + (typeBitOffset + changed.size() + 7) / 8;
			buffer.erase(buffer.begin() + headerSize, buffer.begin() + reservedHeaderSize);
			sendService->Send(buffer.data(), buffer.size());
			for(auto &entry : changed)
				entry.first->LastValue.swap(entry.second);
			group.LastSentTick = currentTick;
			group.HasSent = true;
		}
	}
}
#endif
