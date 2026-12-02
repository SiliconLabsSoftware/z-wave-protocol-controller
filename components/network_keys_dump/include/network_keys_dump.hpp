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

/**
 * @brief Seal a plaintext to an X25519 recipient and write the envelope.
 *
 * Construction (per envelope):
 *
 *   zpc_eph_priv, zpc_eph_pub := X25519_keygen()
 *   shared_secret             := X25519(zpc_eph_priv, recipient_pub_key)
 *   aes_key                   := HKDF-SHA256(IKM=shared_secret,
 *                                            salt=zpc_eph_pub || recipient_pub_key,
 *                                            info=HKDF_INFO,
 *                                            length=32)
 *   iv                        := CSPRNG(12 B)
 *   aad                       := magic || version || zpc_eph_pub || recipient_pub_key
 *   ciphertext, auth_tag      := AES-256-GCM-Encrypt(aes_key, iv, aad, plaintext)
 *
 *   file                      := magic(4) || version(1) || zpc_eph_pub(32) || iv(12) || ciphertext(N) || auth_tag(16)
 */

#ifndef NETWORK_KEYS_DUMP_HPP
#define NETWORK_KEYS_DUMP_HPP

#include "crypto.hpp"
#include "sl_status.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace network_keys_dump
{
    inline constexpr std::array<uint8_t, 4> SEAL_MAGIC = {'Z', 'P', 'C', 'K'};
    inline constexpr uint8_t SEAL_VERSION              = 0x01;

    /// HKDF "info" string. Bumping this string (or the SEAL_VERSION byte)
    /// deprecates an old format for a forward-compatible envelope reader.
    inline constexpr char HKDF_INFO[] = "zpc-keydump-v1";

    /**
     * @brief Seal plaintext to an X25519 recipient and write the envelope to disk.
     */
    class NetworkKeysDumpInterface
    {
        public:
            virtual ~NetworkKeysDumpInterface() = default;

            /**
             * @brief Seal plaintext to a recipient identified by an X25519 public key loaded from a PEM file.
             *
             * @param recipient_pubkey_pem_path Path to a PEM-encoded X25519 public key.
             * @param plaintext Pointer to plaintext bytes.
             * @param plaintext_len Length of plaintext.
             * @param[out] out_envelope The sealed envelope. Cleared when sealing fails after the key is loaded.
             * @param[out] out_recipient_fingerprint Optional. If non-null, receives the SHA-256 fingerprint of the raw 32-byte recipient public key.
             * @return SL_STATUS_OK on success.
             * @return SL_STATUS_NULL_POINTER on invalid arguments.
             * @return SL_STATUS_NOT_FOUND if the PEM file cannot be opened.
             * @return SL_STATUS_INVALID_TYPE if the PEM is not an X25519 public key.
             * @return SL_STATUS_FAIL if the PEM cannot be parsed.
             * @return SL_STATUS_ABORT on ephemeral key generation, key agreement, HKDF, random generation, or AES-GCM failure.
             */
            virtual sl_status_t seal_to_x25519_pem(const std::string &recipient_pubkey_pem_path, const uint8_t *plaintext, std::size_t plaintext_len, std::vector<uint8_t> &out_envelope, std::array<uint8_t, crypto::sha256_digest_size> *out_recipient_fingerprint = nullptr) = 0;

            /**
             * @brief Atomically write data to path with hardened permissions.
             *
             * Creates missing parent directories with mode 0700. Refuses a parent that is world-writable or a symlink.
             * Writes "<path>.tmp" with mode 0600, fsyncs, then renames it into place.
             *
             * @param path Final destination path.
             * @param data Pointer to bytes to write.
             * @param len Length of the data to write.
             * @return SL_STATUS_OK on success.
             * @return SL_STATUS_NOT_FOUND if a parent directory does not exist and cannot be created.
             * @return SL_STATUS_PERMISSION if the parent directory is world-writable or a symlink, or if open or rename returns EACCES.
             * @return SL_STATUS_INVALID_PARAMETER if path is empty.
             * @return SL_STATUS_NULL_POINTER if data is null and len is not zero.
             * @return SL_STATUS_FAIL on other I/O errors.
             */
            virtual sl_status_t write_network_keys_dump(const std::string &path, const uint8_t *data, std::size_t len) = 0;
    };

    /**
     * @brief Get the shared implementation, built on crypto::default_crypto().
     * @return Reference to a single instance that lives until the program exits.
     */
    NetworkKeysDumpInterface &default_network_keys_dump();
}  // namespace network_keys_dump

#endif
