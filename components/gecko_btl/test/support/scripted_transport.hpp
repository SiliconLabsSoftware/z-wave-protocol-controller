#ifndef GECKO_BTL_SCRIPTED_TRANSPORT_HPP
#define GECKO_BTL_SCRIPTED_TRANSPORT_HPP

#include "transport_mock.hpp"

#include <deque>
#include <map>
#include <string>
#include <vector>

namespace gecko_btl::test
{
    /**
     * @brief Transport mock that plays a script of read results and records the writes.
     *
     * Each read() takes the next scripted entry. An exhausted script gives io_status::timeout, like a silent bootloader.
     */
    class scripted_transport : public testing::NiceMock<transport_mock>
    {
        public:
            scripted_transport()
            {
                ON_CALL(*this, write).WillByDefault([this](const uint8_t *data, size_t length) {
                    writes.emplace_back(reinterpret_cast<const char *>(data), length);
                    const auto failure = write_failures_.find(writes.size() - 1);
                    return failure == write_failures_.end() ? io_status::ok : failure->second;
                });
                ON_CALL(*this, read).WillByDefault([this](uint8_t *buffer, size_t size, std::chrono::milliseconds timeout, size_t &received) {
                    read_timeouts.push_back(timeout);
                    if (script_.empty()) {
                        return io_status::timeout;
                    }
                    const entry next = std::move(script_.front());
                    script_.pop_front();
                    if (next.status != io_status::ok) {
                        return next.status;
                    }
                    EXPECT_GE(size, next.bytes.size()) << "the chunk does not fit the read buffer";
                    received = std::min(size, next.bytes.size());
                    std::copy_n(next.bytes.begin(), received, buffer);
                    return io_status::ok;
                });
            }

            /// The next read delivers these bytes.
            void feed(std::string bytes)
            {
                script_.push_back({io_status::ok, std::move(bytes)});
            }

            /// The next read fails with this status (timeout means that the bootloader stays silent).
            void feed(io_status status)
            {
                script_.push_back({status, {}});
            }

            /// The write with this index (0 is the first write) fails with this status. It is still recorded.
            void fail_write(size_t index, io_status status)
            {
                write_failures_[index] = status;
            }

            std::vector<std::string> writes;
            std::vector<std::chrono::milliseconds> read_timeouts;

        private:
            struct entry {
                    io_status status;
                    std::string bytes;
            };

            std::deque<entry> script_;
            std::map<size_t, io_status> write_failures_;
    };
}  // namespace gecko_btl::test

#endif
