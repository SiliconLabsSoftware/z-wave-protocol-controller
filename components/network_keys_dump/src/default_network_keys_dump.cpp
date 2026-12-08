#include "network_keys_dump_impl.hpp"

#include "crypto.hpp"

namespace network_keys_dump
{
    NetworkKeysDumpInterface &default_network_keys_dump()
    {
        static NetworkKeysDump instance(crypto::default_crypto());
        return instance;
    }
}  // namespace network_keys_dump
