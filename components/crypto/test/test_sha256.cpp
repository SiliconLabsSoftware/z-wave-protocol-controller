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
#include <cstring>

#include "crypto.hpp"
#include "test_crypto_injection_fixture.hpp"
#include "test_fixture.hpp"

namespace
{
    // FIPS 180-4 SHA-256("abc").
    const std::array<uint8_t, crypto::sha256_digest_size> kSha256Abc {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};

    // FIPS 180-4 SHA-256("").
    const std::array<uint8_t, crypto::sha256_digest_size> kSha256Empty {0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24, 0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55};
}  // namespace

// SHA-256 of the FIPS 180-4 "abc" message.
TEST_F(Sha256, Fips1804Abc)
{
    const uint8_t message[] = {'a', 'b', 'c'};
    std::array<uint8_t, crypto::sha256_digest_size> digest {};
    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().sha256_compute(message, digest));
    EXPECT_EQ(kSha256Abc, digest);
}

// SHA-256 of the empty message.
TEST_F(Sha256, Fips1804Empty)
{
    std::array<uint8_t, crypto::sha256_digest_size> digest {};
    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().sha256_compute({}, digest));
    EXPECT_EQ(kSha256Empty, digest);
}

// A PSA hash error is returned as the matching sl_status_t and the digest is unchanged.
TEST_F(Sha256Injection, PropagatesHashFailure)
{
    const uint8_t message[] = {'a'};
    std::array<uint8_t, crypto::sha256_digest_size> digest;
    digest.fill(0xa5);
    const auto original = digest;
    EXPECT_CALL(mock, hash_compute(PSA_ALG_SHA_256, _, _, _)).WillOnce(Return(PSA_ERROR_NOT_SUPPORTED));

    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, algorithms.sha256_compute(message, digest));
    EXPECT_EQ(original, digest);
}

// A successful hash that does not write 32 bytes is a failure.
TEST_F(Sha256Injection, RejectsUnexpectedDigestLength)
{
    std::array<uint8_t, crypto::sha256_digest_size> digest {};
    EXPECT_CALL(mock, hash_compute(PSA_ALG_SHA_256, _, _, _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(crypto::sha256_digest_size - 1), Return(PSA_SUCCESS)));

    EXPECT_EQ(SL_STATUS_FAIL, algorithms.sha256_compute({}, digest));
}
