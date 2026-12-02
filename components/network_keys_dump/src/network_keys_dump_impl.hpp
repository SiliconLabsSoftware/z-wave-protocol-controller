#ifndef NETWORK_KEYS_DUMP_IMPL_HPP
#define NETWORK_KEYS_DUMP_IMPL_HPP

#include "network_keys_dump.hpp"

namespace network_keys_dump
{
    class NetworkKeysDump : public NetworkKeysDumpInterface
    {
        public:
            /**
             * @brief Construct a dump implementation on top of the given crypto backend.
             *
             * @param crypto Crypto backend to use; not owned and must outlive this instance.
             */
            explicit NetworkKeysDump(const crypto::CryptoInterface &crypto) : crypto_(crypto) {}

            sl_status_t seal_to_x25519_pem(const std::string &recipient_pubkey_pem_path, const uint8_t *plaintext, std::size_t plaintext_len, std::vector<uint8_t> &out_envelope, std::array<uint8_t, crypto::sha256_digest_size> *out_recipient_fingerprint = nullptr) override;
            sl_status_t write_network_keys_dump(const std::string &path, const uint8_t *data, std::size_t len) override;

        private:
            const crypto::CryptoInterface &crypto_;
    };
}  // namespace network_keys_dump

#endif
