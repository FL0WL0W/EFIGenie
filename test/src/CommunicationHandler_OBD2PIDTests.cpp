#include "DiagnosticOperationsTest.h"
#include "CommunicationHandlers/CommunicationHandler_OBD2PIDRequester.h"
#include "CommunicationHandlers/CommunicationHandler_OBD2PIDResponder.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <array>
#include <cstring>

#include "MockCommunicationService.h"

namespace EFIGenie
{
	using CommunicationHandler_OBD2PIDTests = DiagnosticOperationsTest;

	TEST_F(CommunicationHandler_OBD2PIDTests, RegisteredPIDReturnsOperationPayload)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		ASSERT_TRUE(service.RegisterPID(0x04, byte));

		EXPECT_CALL(communicationService, Send(testing::_, 3))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x04, 0x7f };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t request[] = { 0x01, 0x04 };
		EXPECT_EQ(communicationService.Receive(request, sizeof(request)), sizeof(request));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, ScalarPayloadUsesNetworkByteOrder)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		ASSERT_TRUE(service.RegisterPID(0x0c, word));

		EXPECT_CALL(communicationService, Send(testing::_, 4))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x0c, 0x12, 0x34 };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t request[] = { 0x01, 0x0c };
		EXPECT_EQ(communicationService.Receive(request, sizeof(request)), sizeof(request));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, OtherPayloadPreservesOperationByteOrder)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		ASSERT_TRUE(service.RegisterPID(0x0d, array));

		EXPECT_CALL(communicationService, Send(testing::_, 6))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x0d, 0x12, 0x34, 0x56, 0x78 };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t request[] = { 0x01, 0x0d };
		EXPECT_EQ(communicationService.Receive(request, sizeof(request)), sizeof(request));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, UnsupportedService1PIDsAreConsumed)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		const uint8_t unsupportedService[] = { 0x02, 0x04 };
		const uint8_t unsupportedPID[] = { 0x01, 0x05 };
		const uint8_t incompleteService1[] = { 0x01 };

		EXPECT_CALL(communicationService, Send(testing::_, testing::_)).Times(0);
		EXPECT_EQ(communicationService.Receive(unsupportedService, sizeof(unsupportedService)), 0u);
		EXPECT_EQ(communicationService.Receive(unsupportedPID, sizeof(unsupportedPID)), sizeof(unsupportedPID));
		EXPECT_EQ(communicationService.Receive(incompleteService1, sizeof(incompleteService1)), 0u);
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, RejectsOperationsWithParameters)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		EXPECT_FALSE(service.RegisterPID(0x04, parameter));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, SupportedPIDRequestReturnsBitmap)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		ASSERT_TRUE(service.RegisterPID(0x01, byte));
		ASSERT_TRUE(service.RegisterPID(0x08, byte));
		ASSERT_TRUE(service.RegisterPID(0x1f, byte));

		EXPECT_CALL(communicationService, Send(testing::_, 6))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x00, 0x81, 0x00, 0x00, 0x02 };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t request[] = { 0x01, 0x00 };
		EXPECT_EQ(communicationService.Receive(request, sizeof(request)), sizeof(request));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, SupportedPIDBitmapAdvertisesNextPage)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		PIDResponder service(&communicationService);
		ASSERT_TRUE(service.RegisterPID(0x21, byte));

		EXPECT_CALL(communicationService, Send(testing::_, 6))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x00, 0x00, 0x00, 0x00, 0x01 };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t request[] = { 0x01, 0x00 };
		EXPECT_EQ(communicationService.Receive(request, sizeof(request)), sizeof(request));

		EXPECT_CALL(communicationService, Send(testing::_, 6))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x41, 0x20, 0x80, 0x00, 0x00, 0x00 };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});

		const uint8_t nextPageRequest[] = { 0x01, 0x20 };
		EXPECT_EQ(communicationService.Receive(nextPageRequest, sizeof(nextPageRequest)), sizeof(nextPageRequest));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, RequestPIDSendsService1Request)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		CommunicationHandler_OBD2PIDRequester service(&communicationService);

		EXPECT_CALL(communicationService, Send(testing::_, 2))
			.WillOnce([](const void *data, size_t) {
				const uint8_t expected[] = { 0x01, 0x0c };
				EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
			});
		EXPECT_TRUE(service.RequestPID(0x0c));
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, MatchingService1ResponseCallsRegisteredCallback)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		CommunicationHandler_OBD2PIDRequester service(&communicationService);
		unsigned int calls = 0;
		service.RegisterReceivedPID(0x0c, [&](const void *data, size_t length) {
			++calls;
			const uint8_t expected[] = { 0x12, 0x34 };
			ASSERT_EQ(length, sizeof(expected));
			EXPECT_EQ(std::memcmp(data, expected, sizeof(expected)), 0);
		});

		const uint8_t unrelated[] = { 0x41, 0x0d, 0x55 };
		const uint8_t response[] = { 0x41, 0x0c, 0x12, 0x34 };
		EXPECT_EQ(communicationService.Receive(unrelated, sizeof(unrelated)), sizeof(unrelated));
		EXPECT_EQ(calls, 0u);
		EXPECT_EQ(communicationService.Receive(response, sizeof(response)), sizeof(response));
		EXPECT_EQ(calls, 1u);
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, UnregisterReceivedPIDStopsCallback)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		CommunicationHandler_OBD2PIDRequester service(&communicationService);
		unsigned int calls = 0;
		const auto callbackId = service.RegisterReceivedPID(0x04, [&](const void *, size_t) { ++calls; });
		service.UnregisterReceivedPID(callbackId);

		const uint8_t response[] = { 0x41, 0x04, 0x7f };
		EXPECT_EQ(communicationService.Receive(response, sizeof(response)), sizeof(response));
		EXPECT_EQ(calls, 0u);
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, MultipleCallbacksCanRegisterForSamePID)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		CommunicationHandler_OBD2PIDRequester service(&communicationService);
		unsigned int firstCalls = 0;
		unsigned int secondCalls = 0;
		service.RegisterReceivedPID(0x04, [&](const void *, size_t) { ++firstCalls; });
		service.RegisterReceivedPID(0x04, [&](const void *, size_t) { ++secondCalls; });

		const uint8_t response[] = { 0x41, 0x04, 0x7f };
		EXPECT_EQ(communicationService.Receive(response, sizeof(response)), sizeof(response));
		EXPECT_EQ(firstCalls, 1u);
		EXPECT_EQ(secondCalls, 1u);
	}

	TEST_F(CommunicationHandler_OBD2PIDTests, UnregisterReceivedPIDOnlyRemovesMatchingRegistration)
	{
		EmbeddedIOServices::MockCommunicationService communicationService;
		CommunicationHandler_OBD2PIDRequester service(&communicationService);
		unsigned int firstCalls = 0;
		unsigned int secondCalls = 0;
		const auto firstId = service.RegisterReceivedPID(0x04, [&](const void *, size_t) { ++firstCalls; });
		const auto secondId = service.RegisterReceivedPID(0x04, [&](const void *, size_t) { ++secondCalls; });
		EXPECT_NE(firstId, secondId);
		service.UnregisterReceivedPID(firstId);

		const uint8_t response[] = { 0x41, 0x04, 0x7f };
		EXPECT_EQ(communicationService.Receive(response, sizeof(response)), sizeof(response));
		EXPECT_EQ(firstCalls, 0u);
		EXPECT_EQ(secondCalls, 1u);
	}
}
