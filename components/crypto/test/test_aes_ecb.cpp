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

#include <gtest/gtest.h>

#include "crypto.hpp"
#include "test_fixture.hpp"
#include "test_crypto_injection_fixture.hpp"

namespace
{
    void ExpectBytesEq(const uint8_t *expected, const uint8_t *actual, size_t len)
    {
        EXPECT_THAT(std::vector<uint8_t>(actual, actual + len), ::testing::ElementsAreArray(expected, len));
    }
}  // namespace

TEST_F(AesEcb, NistEncryptVector)
{
    const uint8_t key[] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const uint8_t in[]  = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const uint8_t out[] = {0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60, 0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97};
    uint8_t buffer[16];

    ASSERT_EQ(SL_STATUS_OK,
              crypto::default_crypto().aes_ecb_encrypt(std::span<const uint8_t, crypto::aes_128_key_size>(key, crypto::aes_128_key_size), std::span<const uint8_t, crypto::aes_block_size>(in, crypto::aes_block_size), std::span<uint8_t, crypto::aes_block_size>(buffer, crypto::aes_block_size)));
    ExpectBytesEq(out, buffer, 16);
}

TEST_F(AesEcb, ReinitializesAfterPsaFree)
{
    const uint8_t key[] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const uint8_t in[]  = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const uint8_t out[] = {0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60, 0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97};
    uint8_t buffer[16];

    EXPECT_EQ(SL_STATUS_OK,
              crypto::default_crypto().aes_ecb_encrypt(std::span<const uint8_t, crypto::aes_128_key_size>(key, crypto::aes_128_key_size), std::span<const uint8_t, crypto::aes_block_size>(in, crypto::aes_block_size), std::span<uint8_t, crypto::aes_block_size>(buffer, crypto::aes_block_size)));
    mbedtls_psa_crypto_free();

    ASSERT_EQ(SL_STATUS_OK,
              crypto::default_crypto().aes_ecb_encrypt(std::span<const uint8_t, crypto::aes_128_key_size>(key, crypto::aes_128_key_size), std::span<const uint8_t, crypto::aes_block_size>(in, crypto::aes_block_size), std::span<uint8_t, crypto::aes_block_size>(buffer, crypto::aes_block_size)));
    ExpectBytesEq(out, buffer, 16);
}

TEST_F(AesEcb, NistDecryptVector)
{
    const std::array<uint8_t, crypto::aes_128_key_size> key = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const std::array<uint8_t, crypto::aes_block_size> in    = {0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60, 0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97};
    const uint8_t expected[]                                = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    std::array<uint8_t, crypto::aes_block_size> buffer {};

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().aes_ecb_decrypt(key, in, buffer));
    ExpectBytesEq(expected, buffer.data(), buffer.size());
}

TEST_F(AesEcb, EncryptCppApi)
{
    const std::array<uint8_t, crypto::aes_128_key_size> key = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const std::array<uint8_t, crypto::aes_block_size> in    = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const uint8_t expected[]                                = {0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60, 0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97};
    std::array<uint8_t, crypto::aes_block_size> buffer {};

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().aes_ecb_encrypt(key, in, buffer));
    ExpectBytesEq(expected, buffer.data(), buffer.size());
}

TEST_F(AesEcbInjection, DecryptUsesInjectedPsaWrappers)
{
    expect_import_failure(PSA_KEY_USAGE_DECRYPT, PSA_ALG_ECB_NO_PADDING);
    EXPECT_EQ(SL_STATUS_ALLOCATION_FAILED, algorithms.aes_ecb_decrypt(key, input, output));
}

TEST_F(AesEcbInjection, DestroysImportedKeyWhenEncryptionFails)
{
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(key)), _, PSA_KEY_TYPE_AES, crypto::aes_128_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, cipher_encrypt(42, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(input)), SameBuffer(std::span(output)), _)).WillOnce(Return(PSA_ERROR_BAD_STATE));
    EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_INVALID_STATE, algorithms.aes_ecb_encrypt(key, input, output));
}

TEST_F(AesEcbInjection, DecryptReleasesKeyWhenOperationFails)
{
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, crypto_init()).WillOnce(Return(PSA_SUCCESS));
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_DECRYPT, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(key)), _, PSA_KEY_TYPE_AES, crypto::aes_128_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, cipher_decrypt(42, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(input)), SameBuffer(std::span(output)), _)).WillOnce(Return(PSA_ERROR_BAD_STATE));
    EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_INVALID_STATE, algorithms.aes_ecb_decrypt(key, input, output));
}

TEST_F(AesEcbInjection, KeyCleanupFailureDoesNotReplaceSuccessfulResult)
{
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(key)), _, PSA_KEY_TYPE_AES, crypto::aes_128_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, cipher_encrypt(42, PSA_ALG_ECB_NO_PADDING, _, _, _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<4>(output.size()), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_ERROR_GENERIC_ERROR));

    EXPECT_EQ(SL_STATUS_OK, algorithms.aes_ecb_encrypt(key, input, output));
}

TEST_F(AesEcbInjection, EncryptChecksOutputLengthAndReleasesKey)
{
    for (const size_t length: {size_t {0}, size_t {crypto::aes_block_size - 1}, size_t {crypto::aes_block_size + 1}}) {
        SCOPED_TRACE(length);
        ::testing::InSequence sequence;
        EXPECT_CALL(mock, crypto_init()).WillOnce(Return(PSA_SUCCESS));
        EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(key)), _, PSA_KEY_TYPE_AES, crypto::aes_128_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
        EXPECT_CALL(mock, cipher_encrypt(42, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(input)), SameBuffer(std::span(output)), _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<4>(length), Return(PSA_SUCCESS)));
        EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

        EXPECT_EQ(SL_STATUS_FAIL, algorithms.aes_ecb_encrypt(key, input, output));
    }
}

TEST_F(AesEcbInjection, DecryptChecksOutputLengthAndReleasesKey)
{
    for (const size_t length: {size_t {0}, size_t {crypto::aes_block_size - 1}, size_t {crypto::aes_block_size + 1}}) {
        SCOPED_TRACE(length);
        ::testing::InSequence sequence;
        EXPECT_CALL(mock, crypto_init()).WillOnce(Return(PSA_SUCCESS));
        EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_DECRYPT, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(key)), _, PSA_KEY_TYPE_AES, crypto::aes_128_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
        EXPECT_CALL(mock, cipher_decrypt(42, PSA_ALG_ECB_NO_PADDING, SameBuffer(std::span(input)), SameBuffer(std::span(output)), _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<4>(length), Return(PSA_SUCCESS)));
        EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

        EXPECT_EQ(SL_STATUS_FAIL, algorithms.aes_ecb_decrypt(key, input, output));
    }
}
