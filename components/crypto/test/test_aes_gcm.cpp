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

#include "crypto.hpp"
#include "test_crypto_injection_fixture.hpp"
#include "test_fixture.hpp"

namespace
{
    // AES-256-GCM (NIST SP 800-38D, 96-bit IV). Key 00..1f, IV 00..0b, AAD 00..0f, plaintext 10..1f.
    // Ciphertext and tag computed independently with the cryptography library's AESGCM.
    const std::array<uint8_t, crypto::aes_256_key_size> kKey {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    const std::array<uint8_t, crypto::aes_gcm_iv_size> kIv {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b};
    const std::array<uint8_t, 16> kAad {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
    const std::array<uint8_t, 16> kPlaintext {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    const std::array<uint8_t, 32> kCiphertextAndTag {0x57, 0x13, 0xc4, 0x08, 0xd1, 0xf0, 0xd4, 0x0c, 0x95, 0x58, 0x8d, 0x90, 0xad, 0xf4, 0x66, 0x72, 0x7e, 0xb1, 0xa3, 0x60, 0x1d, 0x8d, 0x62, 0x18, 0xee, 0xbe, 0xfd, 0x58, 0x41, 0xa0, 0x11, 0xfc};
    const std::array<uint8_t, crypto::aes_gcm_tag_size> kEmptyTag {0xf4, 0xc2, 0xdb, 0x1d, 0xc3, 0x88, 0x05, 0xa3, 0x7b, 0x92, 0x17, 0x1c, 0x5d, 0x0a, 0x81, 0xcc};
}  // namespace

// AES-256-GCM with plaintext and additional data. The tag is appended to the ciphertext.
TEST_F(AesGcm, EncryptsPlaintextAndAad)
{
    std::array<uint8_t, kCiphertextAndTag.size()> ciphertext {};
    size_t ciphertext_len = 0;

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().aes_256_gcm_encrypt(kKey, kIv, kAad, kPlaintext, ciphertext, ciphertext_len));
    EXPECT_EQ(ciphertext.size(), ciphertext_len);
    EXPECT_EQ(kCiphertextAndTag, ciphertext);
}

// AES-256-GCM with an empty plaintext and empty additional data. The output is the tag alone.
TEST_F(AesGcm, EncryptsEmptyPlaintextAndAad)
{
    std::array<uint8_t, crypto::aes_gcm_tag_size> ciphertext {};
    size_t ciphertext_len = 0;

    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().aes_256_gcm_encrypt(kKey, kIv, {}, {}, ciphertext, ciphertext_len));
    EXPECT_EQ(ciphertext.size(), ciphertext_len);
    EXPECT_EQ(kEmptyTag, ciphertext);
}

// An output buffer smaller than plaintext plus the tag is rejected.
TEST_F(AesGcm, RejectsShortOutput)
{
    std::array<uint8_t, crypto::aes_gcm_tag_size> ciphertext {};
    size_t ciphertext_len = 99;

    EXPECT_EQ(SL_STATUS_WOULD_OVERFLOW, crypto::default_crypto().aes_256_gcm_encrypt(kKey, kIv, {}, kPlaintext, ciphertext, ciphertext_len));
}

// A PSA AEAD error is returned as the matching sl_status_t, and the imported key is destroyed.
TEST_F(AesGcmInjection, PropagatesEncryptFailure)
{
    std::array<uint8_t, 32> ciphertext {};
    size_t ciphertext_len = 0;
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_GCM, _, _, PSA_KEY_TYPE_AES, crypto::aes_256_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, aead_encrypt(42, PSA_ALG_GCM, _, _, _, _, _)).WillOnce(Return(PSA_ERROR_NOT_SUPPORTED));
    EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, algorithms.aes_256_gcm_encrypt(kKey, kIv, {}, {}, ciphertext, ciphertext_len));
}

// A successful encryption that does not write plaintext plus the tag is a failure.
TEST_F(AesGcmInjection, RejectsUnexpectedCiphertextLength)
{
    std::array<uint8_t, 32> ciphertext {};
    size_t ciphertext_len = 0;
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_GCM, _, _, PSA_KEY_TYPE_AES, crypto::aes_256_key_bits)).WillOnce(::testing::DoAll(::testing::SetArgReferee<3>(42), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, aead_encrypt(42, PSA_ALG_GCM, _, _, _, _, _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<6>(crypto::aes_gcm_tag_size), Return(PSA_SUCCESS)));
    EXPECT_CALL(mock, destroy_key(42)).WillOnce(Return(PSA_SUCCESS));

    EXPECT_EQ(SL_STATUS_FAIL, algorithms.aes_256_gcm_encrypt(kKey, kIv, {}, kPlaintext, ciphertext, ciphertext_len));
}

// A failed key import is returned and no key is destroyed.
TEST_F(AesGcmInjection, PropagatesImportFailure)
{
    std::array<uint8_t, 32> ciphertext {};
    size_t ciphertext_len = 0;
    EXPECT_CALL(mock, import_key(PSA_KEY_USAGE_ENCRYPT, PSA_ALG_GCM, _, _, PSA_KEY_TYPE_AES, crypto::aes_256_key_bits)).WillOnce(Return(PSA_ERROR_INSUFFICIENT_MEMORY));
    EXPECT_CALL(mock, destroy_key(_)).Times(0);

    EXPECT_EQ(SL_STATUS_ALLOCATION_FAILED, algorithms.aes_256_gcm_encrypt(kKey, kIv, {}, {}, ciphertext, ciphertext_len));
}
