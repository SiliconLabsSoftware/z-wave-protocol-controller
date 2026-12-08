#include "crypto_impl.hpp"

#include "psa/crypto.h"
#include "psa/psa_helpers.hpp"
#include "psa/psa_resources.hpp"

namespace crypto
{

    sl_status_t Crypto::aes_256_gcm_encrypt(std::span<const uint8_t, crypto::aes_256_key_size> key, std::span<const uint8_t, crypto::aes_gcm_iv_size> iv, std::span<const uint8_t> aad, std::span<const uint8_t> plaintext, std::span<uint8_t> ciphertext, size_t &ciphertext_len) const
    {
        ScopedKey imported_key(psa_wrappers_);
        const psa_algorithm_t algorithm = PSA_ALG_GCM;
        psa_status_t status;

        status = psa_wrappers_.crypto_init();
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = imported_key.import_key(PSA_KEY_USAGE_ENCRYPT, algorithm, key, PSA_KEY_TYPE_AES, crypto::aes_256_key_bits);
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.aead_encrypt(imported_key.id(), algorithm, iv, aad, plaintext, ciphertext, ciphertext_len);
        if (status == PSA_SUCCESS && ciphertext_len != plaintext.size() + crypto::aes_gcm_tag_size) {
            return SL_STATUS_FAIL;
        }
        return psa_status_to_sl_status(status);
    }

}  // namespace crypto
