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
#include <string_view>

#include "crypto.hpp"
#include "test_crypto_injection_fixture.hpp"
#include "test_fixture.hpp"

namespace
{
    // RFC 7748 Alice public key, PEM SubjectPublicKeyInfo.
    constexpr std::string_view kAlicePem = "-----BEGIN PUBLIC KEY-----\n"
                                           "MCowBQYDK2VuAyEAhSDwCYkwp1R0i33ctD73Wg2/Og0mOBr066SpjqqbTmo=\n"
                                           "-----END PUBLIC KEY-----\n";

    // Ed25519 SubjectPublicKeyInfo. The build has no Ed25519 support, so parsing reports an unknown algorithm.
    constexpr std::string_view kEd25519Pem = "-----BEGIN PUBLIC KEY-----\n"
                                             "MCowBQYDK2VwAyEAA6EHv/POEL4dcN0Y50vAmWfk1jCbpQ1fHdyGZBJVMbg=\n"
                                             "-----END PUBLIC KEY-----\n";

    const std::array<uint8_t, crypto::x25519_public_key_size> kAlicePublicKey {0x85, 0x20, 0xf0, 0x09, 0x89, 0x30, 0xa7, 0x54, 0x74, 0x8b, 0x7d, 0xdc, 0xb4, 0x3e, 0xf7, 0x5a, 0x0d, 0xbf, 0x3a, 0x0d, 0x26, 0x38, 0x1a, 0xf4, 0xeb, 0xa4, 0xa9, 0x8e, 0xaa, 0x9b, 0x4e, 0x6a};

    std::span<const uint8_t> pem_bytes(std::string_view pem)
    {
        return {reinterpret_cast<const uint8_t *>(pem.data()), pem.size()};
    }
}  // namespace

// An X25519 PEM public key yields the raw 32-byte RFC 7748 key.
TEST_F(Pem, ParsesX25519SubjectPublicKeyInfo)
{
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    ASSERT_EQ(SL_STATUS_OK, crypto::default_crypto().x25519_public_key_from_pem(pem_bytes(kAlicePem), public_key));
    EXPECT_EQ(kAlicePublicKey, public_key);
}

// A PEM public key of another algorithm is rejected as the wrong type.
TEST_F(Pem, RejectsNonX25519Key)
{
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    EXPECT_EQ(SL_STATUS_INVALID_TYPE, crypto::default_crypto().x25519_public_key_from_pem(pem_bytes(kEd25519Pem), public_key));
}

// Bytes that are not a PEM public key fail to parse.
TEST_F(Pem, RejectsMalformedPem)
{
    const uint8_t malformed[] = {'n', 'o', 't', ' ', 'a', ' ', 'k', 'e', 'y'};
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    EXPECT_EQ(SL_STATUS_FAIL, crypto::default_crypto().x25519_public_key_from_pem(malformed, public_key));
}

// A parsed key whose PSA type is not X25519 is rejected, and the PK context is freed.
TEST_F(PemInjection, RejectsUnexpectedKeyType)
{
    const uint8_t pem[] = {'x'};
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, pk_init(_)).WillOnce(Return());
    EXPECT_CALL(mock, pk_parse_public_key(_, _)).WillOnce(Return(0));
    EXPECT_CALL(mock, pk_get_key_type(_)).WillOnce(Return(PSA_KEY_TYPE_AES));
    EXPECT_CALL(mock, pk_free(_)).WillOnce(Return());

    EXPECT_EQ(SL_STATUS_INVALID_TYPE, algorithms.x25519_public_key_from_pem(pem, public_key));
}

// An exported public key that is not 32 bytes is a failure.
TEST_F(PemInjection, RejectsUnexpectedPublicKeyLength)
{
    const uint8_t pem[] = {'x'};
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, pk_init(_)).WillOnce(Return());
    EXPECT_CALL(mock, pk_parse_public_key(_, _)).WillOnce(Return(0));
    EXPECT_CALL(mock, pk_get_key_type(_)).WillOnce(Return(PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_MONTGOMERY)));
    EXPECT_CALL(mock, pk_get_bitlen(_)).WillOnce(Return(crypto::x25519_key_bits));
    EXPECT_CALL(mock, pk_write_pubkey_psa(_, _, _)).WillOnce(::testing::DoAll(::testing::SetArgReferee<2>(crypto::x25519_public_key_size - 1), Return(0)));
    EXPECT_CALL(mock, pk_free(_)).WillOnce(Return());

    EXPECT_EQ(SL_STATUS_FAIL, algorithms.x25519_public_key_from_pem(pem, public_key));
}

// An X25519 key of the wrong size is rejected.
TEST_F(PemInjection, RejectsUnexpectedKeyBits)
{
    const uint8_t pem[] = {'x'};
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, pk_init(_)).WillOnce(Return());
    EXPECT_CALL(mock, pk_parse_public_key(_, _)).WillOnce(Return(0));
    EXPECT_CALL(mock, pk_get_key_type(_)).WillOnce(Return(PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_MONTGOMERY)));
    EXPECT_CALL(mock, pk_get_bitlen(_)).WillOnce(Return(crypto::x25519_key_bits - 1));
    EXPECT_CALL(mock, pk_free(_)).WillOnce(Return());

    EXPECT_EQ(SL_STATUS_INVALID_TYPE, algorithms.x25519_public_key_from_pem(pem, public_key));
}

// A failed public-key export is a parse failure.
TEST_F(PemInjection, PropagatesExportFailure)
{
    const uint8_t pem[] = {'x'};
    std::array<uint8_t, crypto::x25519_public_key_size> public_key {};
    ::testing::InSequence sequence;
    EXPECT_CALL(mock, pk_init(_)).WillOnce(Return());
    EXPECT_CALL(mock, pk_parse_public_key(_, _)).WillOnce(Return(0));
    EXPECT_CALL(mock, pk_get_key_type(_)).WillOnce(Return(PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_MONTGOMERY)));
    EXPECT_CALL(mock, pk_get_bitlen(_)).WillOnce(Return(crypto::x25519_key_bits));
    EXPECT_CALL(mock, pk_write_pubkey_psa(_, _, _)).WillOnce(Return(MBEDTLS_ERR_PK_BUFFER_TOO_SMALL));
    EXPECT_CALL(mock, pk_free(_)).WillOnce(Return());

    EXPECT_EQ(SL_STATUS_FAIL, algorithms.x25519_public_key_from_pem(pem, public_key));
}
