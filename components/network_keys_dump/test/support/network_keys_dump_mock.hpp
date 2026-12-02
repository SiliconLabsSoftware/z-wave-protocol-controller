#ifndef NETWORK_KEYS_DUMP_MOCK_HPP
#define NETWORK_KEYS_DUMP_MOCK_HPP

#include <gmock/gmock.h>

#include "network_keys_dump.hpp"

namespace network_keys_dump::test
{
    class NetworkKeysDumpMock : public NetworkKeysDumpInterface
    {
        public:
            MOCK_METHOD(sl_status_t, seal_to_x25519_pem, (const std::string &, const uint8_t *, std::size_t, std::vector<uint8_t> &, (std::array<uint8_t, crypto::sha256_digest_size> *)), (override));
            MOCK_METHOD(sl_status_t, write_network_keys_dump, (const std::string &, const uint8_t *, std::size_t), (override));
    };
}  // namespace network_keys_dump::test

#endif
