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

#include "network_keys_dump_impl.hpp"

#include "log.h"
#include "scoped_zeroize.hpp"

#include <array>
#include <cstring>
#include <fstream>
#include <string_view>
#include <vector>

namespace network_keys_dump
{
    namespace
    {
        constexpr std::string_view LOG_TAG = "seal_x25519";

        sl_status_t read_file(const std::string &path, std::vector<uint8_t> &out)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) {
                sl_log_error(LOG_TAG.data(), "Cannot open recipient pubkey PEM: %s", path.c_str());
                return SL_STATUS_NOT_FOUND;
            }
            out.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            if (input.bad()) {
                sl_log_error(LOG_TAG.data(), "Failed to read recipient pubkey PEM: %s", path.c_str());
                return SL_STATUS_FAIL;
            }
            return SL_STATUS_OK;
        }
    }  // namespace

    sl_status_t NetworkKeysDump::seal_to_x25519_pem(const std::string &recipient_pubkey_pem_path, const uint8_t *plaintext, std::size_t plaintext_len, std::vector<uint8_t> &out_envelope, std::array<uint8_t, crypto::sha256_digest_size> *out_recipient_fingerprint)
    {
        if (plaintext_len > 0 && plaintext == nullptr) {
            return SL_STATUS_NULL_POINTER;
        }

        std::vector<uint8_t> pem;
        sl_status_t status = read_file(recipient_pubkey_pem_path, pem);
        if (status != SL_STATUS_OK) {
            return status;
        }

        std::array<uint8_t, crypto::x25519_public_key_size> recipient_pub {};
        status = crypto_.x25519_public_key_from_pem(pem, recipient_pub);
        if (status != SL_STATUS_OK) {
            return status;
        }

        if (out_recipient_fingerprint != nullptr) {
            status = crypto_.sha256_compute(recipient_pub, *out_recipient_fingerprint);
            if (status != SL_STATUS_OK) {
                out_envelope.clear();
                return SL_STATUS_ABORT;
            }
        }

        std::array<uint8_t, crypto::x25519_private_key_size> eph_priv {};
        std::array<uint8_t, crypto::x25519_shared_secret_size> shared {};
        std::array<uint8_t, crypto::aes_256_key_size> aes_key {};
        common::ScopedZeroize clear_eph_priv(eph_priv.data(), eph_priv.size());
        common::ScopedZeroize clear_shared(shared.data(), shared.size());
        common::ScopedZeroize clear_aes_key(aes_key.data(), aes_key.size());

        status = crypto_.generate_random(eph_priv);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG.data(), "Ephemeral X25519 private key generation failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }

        std::array<uint8_t, crypto::x25519_public_key_size> eph_pub {};
        status = crypto_.x25519_derive_public_key(eph_priv, eph_pub);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG.data(), "Ephemeral X25519 public key derivation failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }

        status = crypto_.x25519_derive_shared_secret(eph_priv, recipient_pub, shared);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG.data(), "X25519 shared secret derivation failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }

        std::array<uint8_t, 2 * crypto::x25519_public_key_size> salt {};
        std::memcpy(salt.data(), eph_pub.data(), crypto::x25519_public_key_size);
        std::memcpy(salt.data() + crypto::x25519_public_key_size, recipient_pub.data(), crypto::x25519_public_key_size);
        const auto info = std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(HKDF_INFO), sizeof(HKDF_INFO) - 1);
        status          = crypto_.hkdf_sha256(shared, salt, info, aes_key);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG.data(), "HKDF-SHA256 failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }

        std::array<uint8_t, crypto::aes_gcm_iv_size> iv {};
        status = crypto_.generate_random(iv);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG.data(), "AES-GCM IV generation failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }

        const std::size_t aad_len = SEAL_MAGIC.size() + 1 + crypto::x25519_public_key_size + crypto::x25519_public_key_size;
        std::vector<uint8_t> aad(aad_len);
        std::size_t pos = 0;
        std::memcpy(aad.data() + pos, SEAL_MAGIC.data(), SEAL_MAGIC.size());
        pos += SEAL_MAGIC.size();
        aad[pos++] = SEAL_VERSION;
        std::memcpy(aad.data() + pos, eph_pub.data(), crypto::x25519_public_key_size);
        pos += crypto::x25519_public_key_size;
        std::memcpy(aad.data() + pos, recipient_pub.data(), crypto::x25519_public_key_size);

        const std::size_t header_len = SEAL_MAGIC.size() + 1 + crypto::x25519_public_key_size + crypto::aes_gcm_iv_size;
        out_envelope.assign(header_len + plaintext_len + crypto::aes_gcm_tag_size, 0);
        pos = 0;
        std::memcpy(out_envelope.data() + pos, SEAL_MAGIC.data(), SEAL_MAGIC.size());
        pos += SEAL_MAGIC.size();
        out_envelope[pos++] = SEAL_VERSION;
        std::memcpy(out_envelope.data() + pos, eph_pub.data(), crypto::x25519_public_key_size);
        pos += crypto::x25519_public_key_size;
        std::memcpy(out_envelope.data() + pos, iv.data(), crypto::aes_gcm_iv_size);

        std::size_t ciphertext_len = 0;
        status                     = crypto_.aes_256_gcm_encrypt(aes_key, iv, aad, std::span<const uint8_t>(plaintext, plaintext_len), std::span<uint8_t>(out_envelope.data() + header_len, plaintext_len + crypto::aes_gcm_tag_size), ciphertext_len);
        if (status != SL_STATUS_OK || ciphertext_len != plaintext_len + crypto::aes_gcm_tag_size) {
            sl_log_error(LOG_TAG.data(), "AES-256-GCM encryption failed");
            out_envelope.clear();
            return SL_STATUS_ABORT;
        }
        return SL_STATUS_OK;
    }
}  // namespace network_keys_dump
