#include "crypto_impl.hpp"

#include <vector>

#include "mbedtls/pk.h"
#include "psa/crypto.h"
#include "psa/psa_helpers.hpp"
#include "psa/psa_resources.hpp"

namespace crypto
{

    namespace
    {
        // mbedtls_pk_parse_public_key counts the terminating null in the PEM length.
        std::vector<uint8_t> pem_with_terminator(std::span<const uint8_t> pem)
        {
            std::vector<uint8_t> terminated(pem.begin(), pem.end());
            if (terminated.empty() || terminated.back() != 0) {
                terminated.push_back(0);
            }
            return terminated;
        }
    }  // namespace

    sl_status_t Crypto::x25519_public_key_from_pem(std::span<const uint8_t> pem, std::span<uint8_t, crypto::x25519_public_key_size> public_key) const
    {
        const auto terminated = pem_with_terminator(pem);
        size_t public_key_len = 0;
        psa_status_t status;
        int parsed;

        status = psa_wrappers_.crypto_init();
        if (status != PSA_SUCCESS) {
            return psa_status_to_sl_status(status);
        }

        ScopedPkContext parsed_key(psa_wrappers_);
        parsed = parsed_key.parse_public_key(terminated);
        if (parsed == MBEDTLS_ERR_PK_UNKNOWN_PK_ALG) {
            return SL_STATUS_INVALID_TYPE;
        }
        if (parsed != 0) {
            return SL_STATUS_FAIL;
        }

        const psa_key_type_t x25519_public_key_type = PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_MONTGOMERY);
        if (psa_wrappers_.pk_get_key_type(parsed_key.get()) != x25519_public_key_type || psa_wrappers_.pk_get_bitlen(parsed_key.get()) != crypto::x25519_key_bits) {
            return SL_STATUS_INVALID_TYPE;
        }

        parsed = psa_wrappers_.pk_write_pubkey_psa(parsed_key.get(), public_key, public_key_len);
        if (parsed != 0 || public_key_len != crypto::x25519_public_key_size) {
            return SL_STATUS_FAIL;
        }
        return SL_STATUS_OK;
    }

}  // namespace crypto
