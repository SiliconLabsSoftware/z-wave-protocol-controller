#ifndef PSA_WRAPPERS_MOCK_HPP
#define PSA_WRAPPERS_MOCK_HPP

#include <gmock/gmock.h>

#include "psa/psa_wrappers.hpp"

namespace crypto::test
{
    class PsaWrappersMock : public PsaWrappersInterface
    {
        public:
            MOCK_METHOD(psa_status_t, crypto_init, (), (override));

            MOCK_METHOD(psa_status_t, import_key, (psa_key_usage_t usage, psa_algorithm_t algorithm, std::span<const uint8_t> key, psa_key_id_t &key_id, psa_key_type_t type, size_t bits), (override));
            MOCK_METHOD(psa_status_t, export_public_key, (psa_key_id_t key_id, std::span<uint8_t> data, size_t &data_length), (override));
            MOCK_METHOD(psa_status_t, raw_key_agreement, (psa_algorithm_t algorithm, psa_key_id_t private_key, std::span<const uint8_t> peer_key, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, destroy_key, (psa_key_id_t key_id), (override));

            MOCK_METHOD(psa_status_t, cipher_encrypt, (psa_key_id_t key_id, psa_algorithm_t algorithm, std::span<const uint8_t> input, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, cipher_decrypt, (psa_key_id_t key_id, psa_algorithm_t algorithm, std::span<const uint8_t> input, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, cipher_encrypt_setup, (psa_cipher_operation_t & operation, psa_key_id_t key_id, psa_algorithm_t algorithm), (override));
            MOCK_METHOD(psa_status_t, cipher_set_iv, (psa_cipher_operation_t & operation, std::span<const uint8_t> iv), (override));
            MOCK_METHOD(psa_status_t, cipher_update, (psa_cipher_operation_t & operation, std::span<const uint8_t> input, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, cipher_finish, (psa_cipher_operation_t & operation, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, cipher_abort, (psa_cipher_operation_t & operation), (override));

            MOCK_METHOD(psa_status_t, aead_encrypt, (psa_key_id_t key_id, psa_algorithm_t algorithm, std::span<const uint8_t> nonce, std::span<const uint8_t> additional_data, std::span<const uint8_t> plaintext, std::span<uint8_t> ciphertext, size_t &ciphertext_length), (override));
            MOCK_METHOD(psa_status_t, aead_decrypt, (psa_key_id_t key_id, psa_algorithm_t algorithm, std::span<const uint8_t> nonce, std::span<const uint8_t> additional_data, std::span<const uint8_t> ciphertext, std::span<uint8_t> plaintext, size_t &plaintext_length), (override));

            MOCK_METHOD(psa_status_t, mac_compute, (psa_key_id_t key_id, psa_algorithm_t algorithm, std::span<const uint8_t> input, std::span<uint8_t> mac, size_t &mac_length), (override));

            MOCK_METHOD(psa_status_t, generate_random, (std::span<uint8_t> output), (override));

            MOCK_METHOD(psa_status_t, hash_compute, (psa_algorithm_t algorithm, std::span<const uint8_t> input, std::span<uint8_t> hash, size_t &hash_length), (override));
            MOCK_METHOD(psa_status_t, key_derivation_setup, (psa_key_derivation_operation_t & operation, psa_algorithm_t algorithm), (override));
            MOCK_METHOD(psa_status_t, key_derivation_input_bytes, (psa_key_derivation_operation_t & operation, psa_key_derivation_step_t step, std::span<const uint8_t> data), (override));
            MOCK_METHOD(psa_status_t, key_derivation_output_bytes, (psa_key_derivation_operation_t & operation, std::span<uint8_t> output, size_t &output_length), (override));
            MOCK_METHOD(psa_status_t, key_derivation_abort, (psa_key_derivation_operation_t & operation), (override));

            MOCK_METHOD(void, pk_init, (mbedtls_pk_context & ctx), (override));
            MOCK_METHOD(void, pk_free, (mbedtls_pk_context & ctx), (override));
            MOCK_METHOD(int, pk_parse_public_key, (mbedtls_pk_context & ctx, std::span<const uint8_t> key), (override));
            MOCK_METHOD(psa_key_type_t, pk_get_key_type, (const mbedtls_pk_context &ctx), (override));
            MOCK_METHOD(size_t, pk_get_bitlen, (const mbedtls_pk_context &ctx), (override));
            MOCK_METHOD(int, pk_write_pubkey_psa, (const mbedtls_pk_context &ctx, std::span<uint8_t> output, size_t &output_length), (override));
    };
}  // namespace crypto::test

#endif
