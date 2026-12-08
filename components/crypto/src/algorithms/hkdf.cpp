#include "crypto_impl.hpp"

#include "psa/crypto.h"
#include "psa/psa_helpers.hpp"
#include "psa/psa_resources.hpp"

namespace crypto
{

    sl_status_t Crypto::hkdf_sha256(std::span<const uint8_t> ikm, std::span<const uint8_t> salt, std::span<const uint8_t> info, std::span<uint8_t> output) const
    {
        ScopedKeyDerivation derivation(psa_wrappers_);
        const psa_algorithm_t algorithm = PSA_ALG_HKDF(PSA_ALG_SHA_256);
        size_t output_len               = 0;
        psa_status_t status;

        status = psa_wrappers_.crypto_init();
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = derivation.setup(algorithm);
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.key_derivation_input_bytes(derivation.get(), PSA_KEY_DERIVATION_INPUT_SALT, salt);
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.key_derivation_input_bytes(derivation.get(), PSA_KEY_DERIVATION_INPUT_SECRET, ikm);
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.key_derivation_input_bytes(derivation.get(), PSA_KEY_DERIVATION_INPUT_INFO, info);
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        status = psa_wrappers_.key_derivation_output_bytes(derivation.get(), output, output_len);
        if (status == PSA_SUCCESS && output_len != output.size()) {
            return SL_STATUS_FAIL;
        }
        return psa_status_to_sl_status(status);
    }

}  // namespace crypto
