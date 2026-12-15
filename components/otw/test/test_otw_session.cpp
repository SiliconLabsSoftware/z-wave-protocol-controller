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

#include "otw_session.hpp"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <cstdlib>

using namespace testing;
using gecko_btl::result_status;

class link_mock : public zwave_component::ncp_link
{
    public:
        MOCK_METHOD(sl_status_t, info, (zwapi_chip_data_t &, zwapi_protocol_version_information_t &), (override));
        MOCK_METHOD(sl_status_t, enter_bootloader, (), (override));
        MOCK_METHOD(sl_status_t, write, (const uint8_t *, size_t), (override));
        MOCK_METHOD(int, read, (uint8_t *, size_t, uint32_t), (override));
        MOCK_METHOD(sl_status_t, reconnect, (), (override));
};
class bootloader_mock : public gecko_btl::bootloader
{
    public:
        MOCK_METHOD(bool, is_gbl_image, (const std::vector<uint8_t> &), (const, override));
        MOCK_METHOD(gecko_btl::result, wait_for_menu, (), (override));
        MOCK_METHOD(gecko_btl::result, upload, (const std::vector<uint8_t> &, const gecko_btl::progress_callback &), (override));
        MOCK_METHOD(gecko_btl::result, run, (), (override));
};
class temporary_image
{
    public:
        explicit temporary_image(const std::vector<uint8_t> &data, const char *name = "test.gbl")
        {
            auto pattern          = (std::filesystem::temp_directory_path() / "zpc-otw-XXXXXX").string();
            auto *const directory = mkdtemp(pattern.data());
            if (directory == nullptr) {
                throw std::runtime_error("Could not create test directory");
            }
            path = std::filesystem::path(directory) / name;
            std::ofstream file(path, std::ios::binary);
            file.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
        }
        ~temporary_image()
        {
            std::filesystem::remove(path);
            std::filesystem::remove(path.parent_path());
        }
        std::filesystem::path path;
};
class session_test : public Test
{
    protected:
        StrictMock<link_mock> link;
        StrictMock<bootloader_mock> boot;
        bool stopped = false;
        otw::ncp_transport transport {link, [this] {
                                          return stopped;
                                      }};
        otw::session session {link, boot, transport};
        const std::vector<uint8_t> image {0xeb, 0x17, 0xa6, 3};
        void enter()
        {
            EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
            EXPECT_CALL(boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {result_status::success}));
        }
        void bytes(std::vector<uint8_t> data)
        {
            EXPECT_CALL(link, read(_, _, _)).WillOnce(Invoke([data](uint8_t *buffer, size_t, uint32_t) {
                std::copy(data.begin(), data.end(), buffer);
                return static_cast<int>(data.size());
            }));
        }
        static std::vector<uint8_t> started()
        {
            std::vector<uint8_t> data {
              1,     // SOF
              10,    // length: type through checksum
              0,     // request
              0x0a,  // SERIAL_API_STARTED
              0,     // reset reason
              1,     // always-listening node
              1,     // Serial API version
              2,     // command class list length
              0,
              0,  // command class list: NOP entries
              0   // no Long Range support
            };
            // The Host API checksum XORs length through payload with 0xFF.
            uint8_t checksum = 0xff;
            for (size_t i = 1; i < data.size(); ++i) {
                checksum ^= data[i];
            }
            data.push_back(checksum);
            return data;
        }
};

// Upload progress reaches the caller and a split startup frame is ACKed.
TEST_F(session_test, SuccessAndProgress)
{
    InSequence sequence;
    enter();
    size_t progress = 0;
    EXPECT_CALL(boot, upload(image, _)).WillOnce(Invoke([](const auto &data, const auto &callback) {
        callback(data.size(), data.size());
        return gecko_btl::result {result_status::success};
    }));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    auto data = started();
    bytes({data.begin(), data.begin() + 3});
    bytes({data.begin() + 3, data.end()});
    EXPECT_CALL(link, write(_, 1)).WillOnce(Invoke([](const uint8_t *p, size_t) {
        EXPECT_EQ(*p, 6);
        return SL_STATUS_OK;
    }));
    EXPECT_EQ(session
                .execute(image,
                         [&](size_t sent, size_t total) {
                             EXPECT_EQ(total, image.size());
                             progress = sent;
                         })
                .status,
              otw::reason::success);
    EXPECT_EQ(progress, image.size());
}
// A corrupt startup frame is NAKed before accepting its retransmission.
TEST_F(session_test, RejectChecksumThenAcceptRetransmission)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    auto bad = started();
    bad.back() ^= 1;
    bytes(bad);
    EXPECT_CALL(link, write(_, 1)).WillOnce(Invoke([](const uint8_t *p, size_t) {
        EXPECT_EQ(*p, 0x15);
        return SL_STATUS_OK;
    }));
    bytes(started());
    EXPECT_CALL(link, write(_, 1)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_EQ(session.execute(image).status, otw::reason::success);
}
// No bootloader menu prevents upload and run.
TEST_F(session_test, NoMenuSkipsUploadAndRun)
{
    InSequence sequence;
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {result_status::no_menu}));
    EXPECT_EQ(session.execute(image).status, otw::reason::no_bootloader);
}
// A failed menu recovery records bootloader state and skips run.
TEST_F(session_test, StuckSkipsRun)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::stuck_in_bootloader}));
    auto result = session.execute(image);
    EXPECT_EQ(result.status, otw::reason::stuck_in_bootloader);
    EXPECT_TRUE(result.ncp_in_bootloader);
}
// A returned menu augments the original image rejection.
TEST_F(session_test, PreservesFailureAndObservesMenu)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::file_error, 0x45, "file error 0x45"}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    bytes({'B'});
    bytes({'L', ' ', '>'});
    auto result = session.execute(image);
    EXPECT_EQ(result.status, otw::reason::signature_mismatch);
    EXPECT_TRUE(result.ncp_in_bootloader);
    EXPECT_EQ(result.bootloader_error, "file error 0x45");
    EXPECT_FALSE(result.detail.empty());
}
// A returned bootloader menu makes a successful upload fail to start.
TEST_F(session_test, ApplicationMenuIsFailure)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    bytes({'B', 'L', ' ', '>'});
    EXPECT_EQ(session.execute(image).status, otw::reason::application_not_started);
}
// Serial failure during upload prevents further bootloader commands.
TEST_F(session_test, TransportErrorSkipsRun)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::transport_error}));
    EXPECT_EQ(session.execute(image).status, otw::reason::serial_error);
}
// An active stop refuses session and adapter operations without I/O.
TEST_F(session_test, StopSkipsEverything)
{
    stopped = true;
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
    uint8_t byte {};
    size_t received = 10;
    EXPECT_EQ(transport.read(&byte, 1, std::chrono::seconds(1), received), gecko_btl::io_status::stopped);
    EXPECT_EQ(received, 0);
    EXPECT_EQ(transport.write(&byte, 1), gecko_btl::io_status::stopped);
}
// The adapter preserves successful bytes and maps link errors.
TEST_F(session_test, AdapterForwardsAndMapsErrors)
{
    uint8_t byte    = 7;
    size_t received = 0;
    EXPECT_CALL(link, write(&byte, 1)).WillOnce(Return(SL_STATUS_OK)).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_EQ(transport.write(&byte, 1), gecko_btl::io_status::ok);
    EXPECT_EQ(transport.write(&byte, 1), gecko_btl::io_status::error);
    EXPECT_CALL(link, read(&byte, 1, _)).WillOnce(Return(1)).WillOnce(Return(-1));
    EXPECT_EQ(transport.read(&byte, 1, std::chrono::seconds(1), received), gecko_btl::io_status::ok);
    EXPECT_EQ(received, 1);
    EXPECT_EQ(transport.read(&byte, 1, std::chrono::seconds(1), received), gecko_btl::io_status::error);
}
// A missing file refuses admission and clears stale image bytes.
TEST_F(session_test, MissingImageClearsOutput)
{
    std::vector<uint8_t> data {1};
    EXPECT_EQ(session.prepare("/no/such/file.gbl", data).status, otw::reason::invalid_image);
    EXPECT_TRUE(data.empty());
}
// Every specified bootloader error preserves the raw line and has a typed reason.
TEST_F(session_test, MapsEveryBootloaderFailure)
{
    struct mapping {
            result_status status;
            uint8_t code;
            otw::reason reason;
    };
    const mapping cases[] = {
      {result_status::block_error, 0x21, otw::reason::block_header_error},
      {result_status::block_error, 0x18, otw::reason::transfer_cancelled},
      {result_status::block_error, 0xff, otw::reason::unknown_block_error},
      {result_status::file_error, 0x41, otw::reason::gbl_version_unsupported},
      {result_status::file_error, 0x43, otw::reason::image_checksum_error},
      {result_status::file_error, 0x44, otw::reason::image_unparsable},
      {result_status::file_error, 0x45, otw::reason::signature_mismatch},
      {result_status::file_error, 0x4f, otw::reason::invalid_image},
      {result_status::file_error, 0x50, otw::reason::no_key},
      {result_status::file_error, 0x18, otw::reason::image_rejected},
      {result_status::file_error, 0xff, otw::reason::unknown_file_error},
      {result_status::timeout, 0, otw::reason::timeout},
      {result_status::retry_limit, 0, otw::reason::retry_limit},
    };
    for (auto entry: cases) {
        enter();
        EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {entry.status, entry.code, "raw error"}));
        EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
        bytes({'B', 'L', ' ', '>'});
        auto result = session.execute(image);
        EXPECT_EQ(result.status, entry.reason);
        EXPECT_EQ(result.bootloader_error, entry.status == result_status::block_error || entry.status == result_status::file_error ? "raw error" : "");
        EXPECT_FALSE(result.detail.empty());
        Mock::VerifyAndClearExpectations(&link);
        Mock::VerifyAndClearExpectations(&boot);
    }
}
// Header and chip checks refuse invalid inputs before returning accepted bytes.
TEST_F(session_test, Prechecks)
{
    auto pattern          = (std::filesystem::temp_directory_path() / "zpc-otw-XXXXXX").string();
    auto *const directory = mkdtemp(pattern.data());
    ASSERT_NE(directory, nullptr);
    const auto path = std::filesystem::path(directory) / "test.gbl";
    struct cleanup {
            std::filesystem::path path;
            ~cleanup()
            {
                std::filesystem::remove(path);
                std::filesystem::remove(path.parent_path());
            }
    } cleanup {path};
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(image.data()), image.size());
    }
    std::vector<uint8_t> data;
    EXPECT_CALL(boot, is_gbl_image(image)).WillOnce(Return(false));
    EXPECT_EQ(session.prepare(path, data).status, otw::reason::invalid_image);
    EXPECT_TRUE(data.empty());
    EXPECT_CALL(boot, is_gbl_image(image)).WillRepeatedly(Return(true));
    EXPECT_CALL(link, info(_, _)).WillOnce(Invoke([](auto &chip, auto &) {
        chip.chip_type = 6;
        return SL_STATUS_OK;
    }));
    EXPECT_EQ(session.prepare(path, data).status, otw::reason::not_supported);
    EXPECT_TRUE(data.empty());
    EXPECT_CALL(link, info(_, _)).WillOnce(Invoke([](auto &chip, auto &) {
        chip.chip_type = 7;
        return SL_STATUS_OK;
    }));
    EXPECT_EQ(session.prepare(path, data).status, otw::reason::success);
    EXPECT_EQ(data, image);
}
// Prompt-shaped payload bytes cannot be mistaken for a bootloader menu.
TEST_F(session_test, BinaryPromptIsNotBootloader)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    // SOF, length, request, unrelated function, payload, XOR checksum.
    bytes({1, 7, 0, 0x22, 'B', 'L', ' ', '>', 0xca});
    bytes(started());
    EXPECT_CALL(link, write(_, 1)).WillOnce(Invoke([](const uint8_t *response, size_t) {
        EXPECT_EQ(*response, 0x06);  // ACK proves the following STARTED frame was accepted.
        return SL_STATUS_OK;
    }));
    const auto result = session.execute(image);
    EXPECT_EQ(result.status, otw::reason::success);
    EXPECT_FALSE(result.ncp_in_bootloader);
}
// Silence neither invents bootloader state nor fails a completed upload.
TEST_F(session_test, SilenceLeavesDecisionToReconnect)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(link, read(_, _, _)).WillRepeatedly(Return(0));
    const auto result = session.execute(image);
    EXPECT_EQ(result.status, otw::reason::success);
    EXPECT_FALSE(result.ncp_in_bootloader);
}
// Upload can invoke progress even when the caller has no observer.
TEST_F(session_test, MissingProgressObserverIsSafe)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Invoke([](const auto &, const auto &callback) {
        callback(4, 4);
        return gecko_btl::result {result_status::stopped};
    }));
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
}

// A failed enter command never advances to bootloader operations.
TEST_F(session_test, EnterFails)
{
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_EQ(session.execute(image).status, otw::reason::serial_error);
}

// Missing auto-program capability is reported independently of serial failure.
TEST_F(session_test, EnterUnsupported)
{
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_NOT_SUPPORTED));
    EXPECT_EQ(session.execute(image).status, otw::reason::not_supported);
}

// A serial error writing the run command prevents reading startup bytes.
TEST_F(session_test, RunWriteFails)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::transport_error}));
    EXPECT_EQ(session.execute(image).status, otw::reason::serial_error);
}

// A hung-up link while awaiting STARTED is a serial failure.
TEST_F(session_test, StartupReadFails)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(link, read(_, _, _)).WillOnce(Return(-1));
    EXPECT_EQ(session.execute(image).status, otw::reason::serial_error);
}

// STARTED is not accepted if its ACK cannot be written.
TEST_F(session_test, StartupAckFails)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    bytes(started());
    EXPECT_CALL(link, write(_, 1)).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_EQ(session.execute(image).status, otw::reason::serial_error);
}

// A stop arriving during a raw read takes precedence over the link result.
TEST_F(session_test, StopDuringRawRead)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(link, read(_, _, _)).WillOnce(Invoke([this](uint8_t *, size_t, uint32_t) {
        stopped = true;
        return -1;
    }));
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
}

// A stop arriving during an ACK write abandons the session immediately.
TEST_F(session_test, StopDuringRawWrite)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    bytes(started());
    EXPECT_CALL(link, write(_, 1)).WillOnce(Invoke([this](const uint8_t *, size_t) {
        stopped = true;
        return SL_STATUS_OK;
    }));
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
}

// A valid image cannot proceed when controller information is unavailable.
TEST_F(session_test, ControllerInfoFails)
{
    const temporary_image file(image);
    EXPECT_CALL(boot, is_gbl_image(image)).WillOnce(Return(true));
    EXPECT_CALL(link, info(_, _)).WillOnce(Return(SL_STATUS_FAIL));
    std::vector<uint8_t> prepared = image;
    EXPECT_EQ(session.prepare(file.path, prepared).status, otw::reason::serial_error);
    EXPECT_TRUE(prepared.empty());
}

// Empty regular files fail before header or controller queries.
TEST_F(session_test, EmptyImage)
{
    const temporary_image file({});
    std::vector<uint8_t> prepared = image;
    EXPECT_EQ(session.prepare(file.path, prepared).status, otw::reason::invalid_image);
    EXPECT_TRUE(prepared.empty());
}

// A GBL header cannot authorize a file with another extension.
TEST_F(session_test, WrongImageExtension)
{
    const temporary_image file(image, "test.bin");
    std::vector<uint8_t> prepared = image;
    EXPECT_EQ(session.prepare(file.path, prepared).status, otw::reason::invalid_image);
    EXPECT_TRUE(prepared.empty());
}

// A bootloader stop while sending run abandons the update before startup reads.
TEST_F(session_test, RunStops)
{
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::stopped}));
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
}

// Stop observed after entering bootloader prevents the menu wait.
TEST_F(session_test, StopDuringEnter)
{
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Invoke([this] {
        stopped = true;
        return SL_STATUS_FAIL;
    }));
    EXPECT_EQ(session.execute(image).status, otw::reason::stopped);
}

// A stop during controller information lookup refuses prepared image ownership.
TEST_F(session_test, StopDuringInfo)
{
    const temporary_image file(image);
    EXPECT_CALL(boot, is_gbl_image(image)).WillOnce(Return(true));
    EXPECT_CALL(link, info(_, _)).WillOnce(Invoke([this](auto &, auto &) {
        stopped = true;
        return SL_STATUS_FAIL;
    }));
    std::vector<uint8_t> prepared = image;
    EXPECT_EQ(session.prepare(file.path, prepared).status, otw::reason::stopped);
    EXPECT_TRUE(prepared.empty());
}

// A corrupted short length is discarded before accepting a subsequent startup.
TEST_F(session_test, ShortFrameThenStartup)
{
    InSequence sequence;
    enter();
    EXPECT_CALL(boot, upload(_, _)).WillOnce(Return(gecko_btl::result {result_status::success}));
    EXPECT_CALL(boot, run()).WillOnce(Return(gecko_btl::result {result_status::success}));
    bytes({1, 2});  // SOF with length below type + command + checksum minimum.
    bytes(started());
    EXPECT_CALL(link, write(_, 1)).WillOnce(Invoke([](const uint8_t *response, size_t) {
        EXPECT_EQ(*response, 0x06);  // ACK accepts the valid following startup.
        return SL_STATUS_OK;
    }));
    EXPECT_EQ(session.execute(image).status, otw::reason::success);
}
