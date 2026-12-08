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

#include <array>
#include <cstdint>
#include <vector>

#include "crypto.hpp"
#include "test_crypto_injection_fixture.hpp"
#include "test_fixture.hpp"

namespace
{
    constexpr size_t kRfc5869Case1Length = 42;
    constexpr size_t kRfc5869Case2Length = 82;
    constexpr size_t kRfc5869Case3Length = 42;

    // RFC 5869 A.1, HKDF-SHA256, 42-byte output.
    const std::array<uint8_t, kRfc5869Case1Length> kRfc5869Case1 {0x3c, 0xb2, 0x5f, 0x25, 0xfa, 0xac, 0xd5, 0x7a, 0x90, 0x43, 0x4f, 0x64, 0xd0, 0x36, 0x2f, 0x2a, 0x2d, 0x2d, 0x0a, 0x90, 0xcf,
                                                                  0x1a, 0x5a, 0x4c, 0x5d, 0xb0, 0x2d, 0x56, 0xec, 0xc4, 0xc5, 0xbf, 0x34, 0x00, 0x72, 0x08, 0xd5, 0xb8, 0x87, 0x18, 0x58, 0x65};

    // RFC 5869 A.2, HKDF-SHA256, 82-byte output. IKM is 0x00..0x4f, salt is 0x60..0xaf, info is empty.
    const std::array<uint8_t, kRfc5869Case2Length> kRfc5869Case2 {0xbc, 0xc6, 0x71, 0x47, 0xe9, 0x1c, 0x9a, 0x6e, 0xe4, 0x1f, 0x85, 0xd2, 0x72, 0x4c, 0x90, 0x94, 0x76, 0x6d, 0xa1, 0x28, 0x0b, 0xfe, 0x71, 0x1a, 0x0a, 0x64, 0x68, 0xc3,
                                                                  0x62, 0x83, 0xb6, 0xcb, 0x3a, 0x13, 0x3f, 0x7e, 0xc5, 0xdc, 0xd3, 0x3b, 0x3d, 0x6c, 0x43, 0x42, 0xba, 0xdd, 0x36, 0x46, 0x1d, 0x3a, 0x1a, 0xdb, 0x92, 0x38, 0x28, 0x57,
                                                                  0xd9, 0x09, 0x89, 0x67, 0x8c, 0x46, 0x8b, 0x3f, 0x16, 0xca, 0xbe, 0x2d, 0xe8, 0xbf, 0xb7, 0x33, 0xa5, 0xc9, 0x95, 0xb0, 0x5b, 0xbc, 0x40, 0x56, 0x81, 0xa5};

    // RFC 5869 A.3, HKDF-SHA256, empty salt and info, 42-byte output.
    const std::array<uint8_t, kRfc5869Case3Length> kRfc5869Case3 {0x8d, 0xa4, 0xe7, 0x75, 0xa5, 0x63, 0xc1, 0x8f, 0x71, 0x5f, 0x80, 0x2a, 0x06, 0x3c, 0x5a, 0x31, 0xb8, 0xa1, 0x1f, 0x5c, 0x5e,
                                                                  0xe1, 0x87, 0x9e, 0xc3, 0x45, 0x4e, 0x5f, 0x3c, 0x73, 0x8d, 0x2d, 0x9d, 0x20, 0x13, 0x95, 0xfa, 0xa4, 0xb6, 0x1a, 0x96, 0xc8};
}  // namespace

// RFC 5869 test case 1.
TEST_F(Hkdf, Rfc5869Case1)
{
    const std::array<uint8_t, 22> ikm {0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b};
    const std::array<uint8_t, 13> salt {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c};
    const std::array<uint8_t, 10> info {0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9};
    std::array<uint8_t, kRfc5869Case1Length> output {};

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().hkdf_sha256(ikm, salt, info, output));
    EXPECT_EQ(kRfc5869Case1, output);
}

// RFC 5869 test case 2, including an empty info string.
TEST_F(Hkdf, Rfc5869Case2)
{
    std::vector<uint8_t> ikm(0x50);
    std::vector<uint8_t> salt(80);
    for (size_t i = 0; i < ikm.size(); ++i) {
        ikm[i] = static_cast<uint8_t>(i);
    }
    for (size_t i = 0; i < salt.size(); ++i) {
        salt[i] = static_cast<uint8_t>(0x60 + i);
    }
    std::array<uint8_t, kRfc5869Case2Length> output {};

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().hkdf_sha256(ikm, salt, {}, output));
    EXPECT_EQ(kRfc5869Case2, output);
}

// RFC 5869 test case 3, empty salt and empty info.
TEST_F(Hkdf, Rfc5869Case3)
{
    const std::array<uint8_t, 22> ikm {0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b};
    std::array<uint8_t, kRfc5869Case3Length> output {};

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().hkdf_sha256(ikm, {}, {}, output));
    EXPECT_EQ(kRfc5869Case3, output);
}

// A PSA derivation error is returned as the matching sl_status_t.
TEST_F(HkdfInjection, PropagatesSetupFailure)
{
    std::array<uint8_t, 8> output;
    output.fill(0xa5);
    const auto original = output;
    EXPECT_CALL(mock, key_derivation_setup(_, PSA_ALG_HKDF(PSA_ALG_SHA_256))).WillOnce(Return(PSA_ERROR_NOT_SUPPORTED));
    EXPECT_CALL(mock, key_derivation_abort(_)).Times(0);

    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, algorithms.hkdf_sha256({}, {}, {}, output));
    EXPECT_EQ(original, output);
}

// A derived length other than the requested size is a failure, and the operation is aborted.
TEST_F(HkdfInjection, RejectsUnexpectedOutputLength)
{
    std::array<uint8_t, 8> output {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, key_derivation_setup(_, PSA_ALG_HKDF(PSA_ALG_SHA_256))).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_input_bytes(_, PSA_KEY_DERIVATION_INPUT_SALT, _)).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_input_bytes(_, PSA_KEY_DERIVATION_INPUT_SECRET, _)).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_input_bytes(_, PSA_KEY_DERIVATION_INPUT_INFO, _)).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_output_bytes(_, _, _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<2>(output.size() - 1), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, key_derivation_abort(_)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_FAIL, algorithms.hkdf_sha256({}, {}, {}, output));
}

// Each derivation input failure is returned and the operation is aborted.
TEST_F(HkdfInjection, PropagatesInputFailure)
{
    std::array<uint8_t, 4> output {};
    const psa_key_derivation_step_t steps[] = {PSA_KEY_DERIVATION_INPUT_SALT, PSA_KEY_DERIVATION_INPUT_SECRET, PSA_KEY_DERIVATION_INPUT_INFO};
    for (size_t failing_step = 0; failing_step < 3; ++failing_step) {
        SCOPED_TRACE(failing_step);
        ::testing::InSequence sequence;
        EXPECT_CALL(mock, key_derivation_setup(_, PSA_ALG_HKDF(PSA_ALG_SHA_256))).WillOnce(Return(PSA_SUCCESS));
        for (size_t step = 0; step <= failing_step; ++step) {
            EXPECT_CALL(mock, key_derivation_input_bytes(_, steps[step], _)).WillOnce(Return(step == failing_step ? PSA_ERROR_INVALID_ARGUMENT : PSA_SUCCESS));
        }
        EXPECT_CALL(mock, key_derivation_abort(_)).WillOnce(Return(PSA_SUCCESS));

        EXPECT_EQ(SL_STATUS_INVALID_PARAMETER, algorithms.hkdf_sha256({}, {}, {}, output));
    }
}

// A failure while reading derived bytes is returned and the operation is aborted.
TEST_F(HkdfInjection, PropagatesOutputFailure)
{
    std::array<uint8_t, 4> output {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, key_derivation_setup(_, PSA_ALG_HKDF(PSA_ALG_SHA_256))).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_input_bytes(_, _, _)).Times(3).WillRepeatedly(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, key_derivation_output_bytes(_, _, _)).WillOnce(Return(PSA_ERROR_INSUFFICIENT_MEMORY));
    EXPECT_CALL(mock, key_derivation_abort(_)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_ALLOCATION_FAILED, algorithms.hkdf_sha256({}, {}, {}, output));
}
