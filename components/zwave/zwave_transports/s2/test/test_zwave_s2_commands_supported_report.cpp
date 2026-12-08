/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/

#include <cstdint>
#include <gtest/gtest.h>

extern "C" {
#include "S2.h"
#include "S2_external.h"
#include "zwave_s2_internal.h"
#include "zwave_s2_transport.h"

void test_s2_transport_reset_tx_capture(void);
uint8_t test_s2_transport_captured_number_of_responses(void);
}

namespace
{

    // Spec 2026B, Security 2 Command Class v1 command layout.
    constexpr uint8_t kCommandClassSecurity2         = 0x9F;
    constexpr uint8_t kSecurity2NonceGet             = 0x01;
    constexpr uint8_t kSecurity2MessageEncapsulation = 0x03;
    constexpr uint8_t kCommandIndex                  = 1;
    // Sequence Number is not inspected by S2_send_frame. One value stands in for the field.
    constexpr uint8_t kSequenceNumber = 0x01;
    // Properties byte: bit 0 is Extension, bit 1 is Encrypted Extension. Both clear means the header ends here.
    constexpr uint8_t kNoExtensions = 0x00;
    // S2_send_frame returns 1 when zwave_tx_send_data accepts the frame.
    constexpr uint8_t kFrameAccepted = 1;
    // zwave_tx_process arms BACKOFF_CURRENT_SESSION_ID only when this count is greater than zero.
    constexpr uint8_t kNoExpectedResponse  = 0;
    constexpr uint8_t kOneExpectedResponse = 1;
    // Singlecast peer. These NodeIDs are the local and remote fields of s2_connection_t.
    constexpr node_t kLocalNodeId     = 1;
    constexpr node_t kRemoteNodeId    = 3;
    constexpr uint8_t kAccessKeyClass = 2;

    s2_connection_t singlecast_peer()
    {
        s2_connection_t connection = {};
        connection.l_node          = kLocalNodeId;
        connection.r_node          = kRemoteNodeId;
        return connection;
    }

    // libs2 calls this immediately before encrypting and sending the report.
    void mark_commands_supported_report_pending()
    {
        const uint8_t *classes = nullptr;
        uint8_t length         = 0;
        S2_get_commands_supported(kLocalNodeId, kAccessKeyClass, &classes, &length);
    }

    class ZwaveS2CommandsSupportedReport : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                test_s2_transport_reset_tx_capture();
                zwave_s2_transport_init();
                zwave_s2_transport_set_inclusion_in_progress(false);
            }
    };

}  // namespace

// CC:009F.01.0D.11.002 / CC:009F.01.0E.11.001 / CC:009F.01.03.11.001 — Spec 2026B §4.2.6, Security 2 v1.
// The Commands Supported Report is the response to the Get and MUST be sent encrypted,
// so the on-air frame is Message Encapsulation. That report is not itself a request.
TEST_F(ZwaveS2CommandsSupportedReport, EncryptedReportDoesNotExpectAnotherCommand)
{
    mark_commands_supported_report_pending();
    // Header only. The ciphertext that carries command 0x0E is opaque to this send path.
    uint8_t frame[] = {kCommandClassSecurity2, kSecurity2MessageEncapsulation, kSequenceNumber, kNoExtensions};
    ASSERT_EQ(frame[kCommandIndex], kSecurity2MessageEncapsulation);
    s2_connection_t connection = singlecast_peer();

    EXPECT_EQ(kFrameAccepted, S2_send_frame(nullptr, &connection, frame, sizeof(frame)));

    EXPECT_EQ(kNoExpectedResponse, test_s2_transport_captured_number_of_responses());
}

// CC:009F.01.0D.11.002 / CC:009F.01.0E.11.001 / CC:009F.01.03.11.001 — same encrypted report on the callback-less egress.
TEST_F(ZwaveS2CommandsSupportedReport, EncryptedReportWithoutCallbackDoesNotExpectAnotherCommand)
{
    mark_commands_supported_report_pending();
    uint8_t frame[] = {kCommandClassSecurity2, kSecurity2MessageEncapsulation, kSequenceNumber, kNoExtensions};
    ASSERT_EQ(frame[kCommandIndex], kSecurity2MessageEncapsulation);
    s2_connection_t connection = singlecast_peer();

    EXPECT_EQ(kFrameAccepted, S2_send_frame_no_cb(nullptr, &connection, frame, sizeof(frame)));

    EXPECT_EQ(kNoExpectedResponse, test_s2_transport_captured_number_of_responses());
}

// Standalone encrypted requests (NLS Node List Get, etc.) also leave S2_send_frame
// as Message Encapsulation. They still expect a report.
TEST_F(ZwaveS2CommandsSupportedReport, EncryptedRequestStillExpectsAReport)
{
    uint8_t frame[] = {kCommandClassSecurity2, kSecurity2MessageEncapsulation, kSequenceNumber, kNoExtensions};
    ASSERT_EQ(frame[kCommandIndex], kSecurity2MessageEncapsulation);
    s2_connection_t connection = singlecast_peer();

    EXPECT_EQ(kFrameAccepted, S2_send_frame(nullptr, &connection, frame, sizeof(frame)));

    EXPECT_EQ(kOneExpectedResponse, test_s2_transport_captured_number_of_responses());
}

// CC:009F.01.01.11.001 — Spec 2026B §4.2.6, Security 2 v1. Nonce Report MUST be returned for Nonce Get.
TEST_F(ZwaveS2CommandsSupportedReport, NonceGetExpectsNonceReport)
{
    // Nonce Get is three bytes: command class, header 0x01, Sequence Number.
    uint8_t frame[] = {kCommandClassSecurity2, kSecurity2NonceGet, kSequenceNumber};
    ASSERT_EQ(frame[kCommandIndex], kSecurity2NonceGet);
    s2_connection_t connection = singlecast_peer();

    EXPECT_EQ(kFrameAccepted, S2_send_frame(nullptr, &connection, frame, sizeof(frame)));

    EXPECT_EQ(kOneExpectedResponse, test_s2_transport_captured_number_of_responses());
}
