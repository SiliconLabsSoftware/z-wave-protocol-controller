#ifndef GECKO_BTL_TRANSPORT_MOCK_HPP
#define GECKO_BTL_TRANSPORT_MOCK_HPP

#include <gmock/gmock.h>

#include "gecko_btl.hpp"

#include <algorithm>
#include <string>

namespace gecko_btl::test
{
    class transport_mock : public transport
    {
        public:
            MOCK_METHOD(io_status, write, (const uint8_t *, size_t), (override));
            MOCK_METHOD(io_status, read, (uint8_t *, size_t, std::chrono::milliseconds, size_t &), (override));
    };

    /// gMock action for read(): deliver the given bytes and report ok.
    inline auto deliver(std::string bytes)
    {
        return [bytes = std::move(bytes)](uint8_t *buffer, size_t size, std::chrono::milliseconds, size_t &received) {
            EXPECT_GE(size, bytes.size()) << "the chunk does not fit the read buffer";
            received = std::min(size, bytes.size());
            std::copy_n(bytes.begin(), received, buffer);
            return io_status::ok;
        };
    }
}  // namespace gecko_btl::test

#endif
