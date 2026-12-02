#include "crypto_impl.hpp"

#include "psa/crypto.h"
#include "psa/psa_helpers.hpp"
#include "psa/psa_wrappers.hpp"

namespace crypto
{

    sl_status_t Crypto::sha256_compute(std::span<const uint8_t> message, std::span<uint8_t, crypto::sha256_digest_size> digest) const
    {
        size_t digest_len = 0;
        psa_status_t status;

        status = psa_wrappers_.crypto_init();
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.hash_compute(PSA_ALG_SHA_256, message, digest, digest_len);
        if (status == PSA_SUCCESS && digest_len != crypto::sha256_digest_size) {
            return SL_STATUS_FAIL;
        }
        return psa_status_to_sl_status(status);
    }

}  // namespace crypto
