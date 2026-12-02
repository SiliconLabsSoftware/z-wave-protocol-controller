#ifndef CRYPTO_IMPL_HPP
#define CRYPTO_IMPL_HPP

#include "crypto.hpp"

namespace crypto
{
    class PsaWrappersInterface;

    class Crypto : public CryptoInterface
    {
        public:
            /**
             * @brief Construct a crypto backend on top of the given PSA wrappers.
             *
             * @param psa_wrappers PSA wrappers to use; not owned and must outlive this instance.
             */
            explicit Crypto(PsaWrappersInterface &psa_wrappers) : psa_wrappers_(psa_wrappers) {}

            sl_status_t aes_ecb_encrypt(std::span<const uint8_t, crypto::aes_128_key_size> key, std::span<const uint8_t, crypto::aes_block_size> input, std::span<uint8_t, crypto::aes_block_size> output) const override;
            sl_status_t aes_ecb_decrypt(std::span<const uint8_t, crypto::aes_128_key_size> key, std::span<const uint8_t, crypto::aes_block_size> input, std::span<uint8_t, crypto::aes_block_size> output) const override;

            sl_status_t aes_ccm_encrypt(std::span<const uint8_t, crypto::aes_128_key_size> key, size_t tag_len, std::span<const uint8_t> nonce, std::span<const uint8_t> aad, std::span<const uint8_t> plaintext, std::span<uint8_t> ciphertext, size_t &ciphertext_len) const override;
            sl_status_t aes_ccm_decrypt(std::span<const uint8_t, crypto::aes_128_key_size> key, size_t tag_len, std::span<const uint8_t> nonce, std::span<const uint8_t> aad, std::span<const uint8_t> ciphertext, std::span<uint8_t> plaintext, size_t &plaintext_len) const override;

            sl_status_t aes_cmac_compute(std::span<const uint8_t, crypto::aes_128_key_size> key, std::span<const uint8_t> message, std::span<uint8_t, crypto::aes_cmac_output_len> mac) const override;

            sl_status_t aes_ofb_xor(std::span<const uint8_t, crypto::aes_128_key_size> key, std::span<const uint8_t, crypto::aes_block_size> iv, std::span<uint8_t> data) const override;

            sl_status_t aes_cbc_mac(std::span<const uint8_t, crypto::aes_128_key_size> key, std::span<const uint8_t, crypto::aes_block_size> iv, std::span<const uint8_t> data, std::span<uint8_t, crypto::aes_block_size> mac) const override;

            sl_status_t generate_random(std::span<uint8_t> output) const override;

            sl_status_t x25519_derive_public_key(std::span<const uint8_t, crypto::x25519_private_key_size> private_key, std::span<uint8_t, crypto::x25519_public_key_size> public_key) const override;
            sl_status_t x25519_derive_shared_secret(std::span<const uint8_t, crypto::x25519_private_key_size> private_key, std::span<const uint8_t, crypto::x25519_public_key_size> peer_public_key, std::span<uint8_t, crypto::x25519_shared_secret_size> shared_secret) const override;

            sl_status_t aes_ctr_drbg_init(crypto::CtrDrbgContext &ctx, std::span<const uint8_t, crypto::aes_128_ctr_drbg_seed_size> entropy_input, std::span<const uint8_t, crypto::aes_128_ctr_drbg_seed_size> pers_string) const override;
            sl_status_t aes_ctr_drbg_generate(crypto::CtrDrbgContext &ctx, std::span<uint8_t> out) const override;

            sl_status_t sha256_compute(std::span<const uint8_t> message, std::span<uint8_t, crypto::sha256_digest_size> digest) const override;
            sl_status_t hkdf_sha256(std::span<const uint8_t> ikm, std::span<const uint8_t> salt, std::span<const uint8_t> info, std::span<uint8_t> output) const override;
            sl_status_t aes_256_gcm_encrypt(std::span<const uint8_t, crypto::aes_256_key_size> key, std::span<const uint8_t, crypto::aes_gcm_iv_size> iv, std::span<const uint8_t> aad, std::span<const uint8_t> plaintext, std::span<uint8_t> ciphertext, size_t &ciphertext_len) const override;
            sl_status_t x25519_public_key_from_pem(std::span<const uint8_t> pem, std::span<uint8_t, crypto::x25519_public_key_size> public_key) const override;

        private:
            /**
             * @brief Advance the DRBG state and mix in 32 bytes; ctx may be partially updated on failure.
             */
            sl_status_t update_ctr_drbg(crypto::CtrDrbgContext &ctx, std::span<const uint8_t, crypto::aes_128_ctr_drbg_seed_size> data) const;
            PsaWrappersInterface &psa_wrappers_;
    };
}  // namespace crypto

#endif
