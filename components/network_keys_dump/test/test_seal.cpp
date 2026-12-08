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

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "crypto_mock.hpp"
#include "network_keys_dump_impl.hpp"

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
    // RFC 7748 Bob public key, the recipient. PEM is the SubjectPublicKeyInfo of these bytes.
    constexpr std::string_view kRecipientPem = "-----BEGIN PUBLIC KEY-----\n"
                                               "MCowBQYDK2VuAyEA3p7bfXt9wbTTW2HC7OQ1Nz+DQ8hbeGdNrfx+FG+IK08=\n"
                                               "-----END PUBLIC KEY-----\n";

    // Ed25519 SubjectPublicKeyInfo.
    constexpr std::string_view kEd25519Pem = "-----BEGIN PUBLIC KEY-----\n"
                                             "MCowBQYDK2VwAyEAA6EHv/POEL4dcN0Y50vAmWfk1jCbpQ1fHdyGZBJVMbg=\n"
                                             "-----END PUBLIC KEY-----\n";

    // Envelope for plaintext "hello".
    // Ephemeral key is RFC 7748 Alice, recipient is Bob, IV is 00..0b, HKDF info is "zpc-keydump-v1".
    // Generated with Python cryptography (HKDF SHA-256 and AESGCM), the library used by scripts/decrypt_network_keys_dump.py.
    const std::array<uint8_t, 70> kExpectedEnvelope {0x5a, 0x50, 0x43, 0x4b, 0x01, 0x85, 0x20, 0xf0, 0x09, 0x89, 0x30, 0xa7, 0x54, 0x74, 0x8b, 0x7d, 0xdc, 0xb4, 0x3e, 0xf7, 0x5a, 0x0d, 0xbf, 0x3a, 0x0d, 0x26, 0x38, 0x1a, 0xf4, 0xeb, 0xa4, 0xa9, 0x8e, 0xaa, 0x9b,
                                                     0x4e, 0x6a, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x21, 0x16, 0x8f, 0xf1, 0xba, 0xe8, 0xf3, 0x26, 0x75, 0x18, 0xa2, 0x6b, 0xcd, 0xce, 0x7f, 0x37, 0x9a, 0xd9, 0x7e, 0x8c, 0x4a};

    // SHA-256 of the raw Bob public key.
    const std::array<uint8_t, crypto::sha256_digest_size> kRecipientFingerprint {0xf3, 0x5e, 0x56, 0x16, 0x16, 0x0a, 0x30, 0xbf, 0x3c, 0x6e, 0x79, 0xfa, 0x73, 0xc5, 0x76, 0xd4, 0x02, 0x05, 0xe8, 0xfc, 0x3b, 0xa4, 0xe1, 0xc6, 0xdc, 0xf9, 0x3e, 0x6b, 0x98, 0xe8, 0x57, 0xb4};

    const std::array<uint8_t, crypto::x25519_private_key_size> kAlicePrivate {0x77, 0x07, 0x6d, 0x0a, 0x73, 0x18, 0xa5, 0x7d, 0x3c, 0x16, 0xc1, 0x72, 0x51, 0xb2, 0x66, 0x45, 0xdf, 0x4c, 0x2f, 0x87, 0xeb, 0xc0, 0x99, 0x2a, 0xb1, 0x77, 0xfb, 0xa5, 0x1d, 0xb9, 0x2c, 0x2a};
    const std::array<uint8_t, crypto::aes_gcm_iv_size> kIv {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b};

    std::string write_temp(std::string_view contents)
    {
        char path[]  = "/tmp/zpc-pem-XXXXXX";
        const int fd = mkstemp(path);
        EXPECT_GE(fd, 0);
        const auto written = ::write(fd, contents.data(), contents.size());
        EXPECT_EQ(static_cast<ssize_t>(contents.size()), written);
        ::close(fd);
        return path;
    }

    // Real crypto, except generate_random returns the Alice private key and then the fixed IV.
    class FixedRandomCrypto : public crypto::test::CryptoMock
    {
        public:
            FixedRandomCrypto()
            {
                ON_CALL(*this, x25519_public_key_from_pem(_, _)).WillByDefault([](std::span<const uint8_t> pem, std::span<uint8_t, crypto::x25519_public_key_size> out) { return crypto::default_crypto().x25519_public_key_from_pem(pem, out); });
                ON_CALL(*this, sha256_compute(_, _)).WillByDefault([](std::span<const uint8_t> message, std::span<uint8_t, crypto::sha256_digest_size> digest) { return crypto::default_crypto().sha256_compute(message, digest); });
                ON_CALL(*this, x25519_derive_public_key(_, _)).WillByDefault([](std::span<const uint8_t, crypto::x25519_private_key_size> key, std::span<uint8_t, crypto::x25519_public_key_size> out) { return crypto::default_crypto().x25519_derive_public_key(key, out); });
                ON_CALL(*this, x25519_derive_shared_secret(_, _, _)).WillByDefault([](std::span<const uint8_t, crypto::x25519_private_key_size> key, std::span<const uint8_t, crypto::x25519_public_key_size> peer, std::span<uint8_t, crypto::x25519_shared_secret_size> out) {
                    return crypto::default_crypto().x25519_derive_shared_secret(key, peer, out);
                });
                ON_CALL(*this, hkdf_sha256(_, _, _, _)).WillByDefault([](std::span<const uint8_t> ikm, std::span<const uint8_t> salt, std::span<const uint8_t> info, std::span<uint8_t> out) { return crypto::default_crypto().hkdf_sha256(ikm, salt, info, out); });
                ON_CALL(*this, aes_256_gcm_encrypt(_, _, _, _, _, _))
                  .WillByDefault([](std::span<const uint8_t, crypto::aes_256_key_size> key, std::span<const uint8_t, crypto::aes_gcm_iv_size> iv, std::span<const uint8_t> aad, std::span<const uint8_t> plaintext, std::span<uint8_t> ciphertext, size_t &ciphertext_len) {
                      return crypto::default_crypto().aes_256_gcm_encrypt(key, iv, aad, plaintext, ciphertext, ciphertext_len);
                  });
                ON_CALL(*this, generate_random(_)).WillByDefault([](std::span<uint8_t> out) {
                    if (out.size() == kAlicePrivate.size()) {
                        std::copy(kAlicePrivate.begin(), kAlicePrivate.end(), out.begin());
                        return SL_STATUS_OK;
                    }
                    if (out.size() == kIv.size()) {
                        std::copy(kIv.begin(), kIv.end(), out.begin());
                        return SL_STATUS_OK;
                    }
                    return SL_STATUS_FAIL;
                });
            }
    };

    class SealTest : public ::testing::Test
    {
        protected:
            NiceMock<FixedRandomCrypto> crypto;
            network_keys_dump::NetworkKeysDump dump {crypto};
            std::string pem_path;

            void SetUp() override
            {
                pem_path = write_temp(kRecipientPem);
            }

            void TearDown() override
            {
                std::remove(pem_path.c_str());
            }
    };
}  // namespace

// A fixed ephemeral key and IV produce the envelope decrypt_network_keys_dump.py expects.
TEST_F(SealTest, KnownAnswerEnvelope)
{
    const uint8_t plaintext[] = {'h', 'e', 'l', 'l', 'o'};
    std::vector<uint8_t> envelope;
    std::array<uint8_t, crypto::sha256_digest_size> fingerprint {};

    ASSERT_EQ(SL_STATUS_OK, dump.seal_to_x25519_pem(pem_path, plaintext, sizeof(plaintext), envelope, &fingerprint));
    EXPECT_EQ(std::vector<uint8_t>(kExpectedEnvelope.begin(), kExpectedEnvelope.end()), envelope);
    EXPECT_EQ(kRecipientFingerprint, fingerprint);
}

// A null plaintext with a non-zero length is rejected before any crypto call.
TEST_F(SealTest, RejectsNullPlaintext)
{
    std::vector<uint8_t> envelope {0x11};
    EXPECT_EQ(SL_STATUS_NULL_POINTER, dump.seal_to_x25519_pem(pem_path, nullptr, 1, envelope, nullptr));
    EXPECT_EQ(std::vector<uint8_t> {0x11}, envelope);
}

// A missing PEM file is reported as not found and the envelope is left unchanged.
TEST_F(SealTest, MissingPemFile)
{
    std::vector<uint8_t> envelope {0x11};
    EXPECT_EQ(SL_STATUS_NOT_FOUND, dump.seal_to_x25519_pem(pem_path + ".missing", nullptr, 0, envelope, nullptr));
    EXPECT_EQ(std::vector<uint8_t> {0x11}, envelope);
}

// A PEM public key that is not X25519 is rejected.
TEST_F(SealTest, RejectsNonX25519Pem)
{
    const std::string path = write_temp(kEd25519Pem);
    std::vector<uint8_t> envelope {0x11};
    EXPECT_EQ(SL_STATUS_INVALID_TYPE, dump.seal_to_x25519_pem(path, nullptr, 0, envelope, nullptr));
    EXPECT_EQ(std::vector<uint8_t> {0x11}, envelope);
    std::remove(path.c_str());
}

// Bytes that are not a PEM key fail to parse.
TEST_F(SealTest, RejectsMalformedPem)
{
    const std::string path = write_temp("not a key");
    std::vector<uint8_t> envelope {0x11};
    EXPECT_EQ(SL_STATUS_FAIL, dump.seal_to_x25519_pem(path, nullptr, 0, envelope, nullptr));
    EXPECT_EQ(std::vector<uint8_t> {0x11}, envelope);
    std::remove(path.c_str());
}

// Each crypto failure aborts and clears the envelope.
TEST(SealFailure, CryptoFailureClearsEnvelope)
{
    const std::string path = write_temp(kRecipientPem);
    StrictMock<crypto::test::CryptoMock> mock;
    network_keys_dump::NetworkKeysDump dump(mock);
    const uint8_t plaintext[] = {'h'};

    auto seal = [&](std::array<uint8_t, crypto::sha256_digest_size> *fingerprint) {
        std::vector<uint8_t> envelope {0x11};
        const sl_status_t status = dump.seal_to_x25519_pem(path, plaintext, sizeof(plaintext), envelope, fingerprint);
        EXPECT_EQ(SL_STATUS_ABORT, status);
        EXPECT_TRUE(envelope.empty());
        ::testing::Mock::VerifyAndClearExpectations(&mock);
    };

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).WillOnce(Return(SL_STATUS_FAIL));
    seal(nullptr);

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_FAIL));
    seal(nullptr);

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_shared_secret(_, _, _)).WillOnce(Return(SL_STATUS_FAIL));
    seal(nullptr);

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_shared_secret(_, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, hkdf_sha256(_, _, _, _)).WillOnce(Return(SL_STATUS_FAIL));
    seal(nullptr);

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).WillOnce(Return(SL_STATUS_OK)).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_shared_secret(_, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, hkdf_sha256(_, _, _, _)).WillOnce(Return(SL_STATUS_OK));
    seal(nullptr);

    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).Times(2).WillRepeatedly(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_shared_secret(_, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, hkdf_sha256(_, _, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, aes_256_gcm_encrypt(_, _, _, _, _, _)).WillOnce(Return(SL_STATUS_FAIL));
    seal(nullptr);

    // Encryption reports success but not the ciphertext-plus-tag length the envelope requires.
    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, generate_random(_)).Times(2).WillRepeatedly(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_public_key(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, x25519_derive_shared_secret(_, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, hkdf_sha256(_, _, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, aes_256_gcm_encrypt(_, _, _, _, _, _)).WillOnce(Return(SL_STATUS_OK));
    seal(nullptr);

    std::array<uint8_t, crypto::sha256_digest_size> fingerprint {};
    EXPECT_CALL(mock, x25519_public_key_from_pem(_, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(mock, sha256_compute(_, _)).WillOnce(Return(SL_STATUS_FAIL));
    seal(&fingerprint);

    std::remove(path.c_str());
}
