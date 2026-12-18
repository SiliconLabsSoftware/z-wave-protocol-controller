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

#include "otw_image_store.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <unistd.h>
namespace otw
{
    namespace fs = std::filesystem;
    filesystem_image_store::filesystem_image_store(fs::path directory, size_t maximum) : directory(std::move(directory)), maximum(maximum) {}
    bool image_store::valid_name(const std::string &name)
    {
        return name.size() > 4 && name.find_first_of("/\\") == std::string::npos && name.find('\0') == std::string::npos && name.find("..") == std::string::npos && fs::path(name).extension() == ".gbl";
    }
    image_status filesystem_image_store::store(const std::string &name, const std::vector<uint8_t> &data)
    {
        if (!valid_name(name)) {
            return image_status::invalid_image_name;
        }
        if (data.empty()) {
            return image_status::write_failed;
        }
        if (data.size() > maximum) {
            return image_status::image_too_large;
        }
        std::error_code ec;
        fs::create_directories(directory, ec);
        if (ec) {
            return image_status::write_failed;
        }
        // Unique exclusive temporary files keep retries and concurrent writers independent.
        auto temporary = (directory / ".otw-XXXXXX").string();
        int fd         = mkstemp(temporary.data());
        if (fd < 0) {
            return image_status::write_failed;
        }
        bool ok       = true;
        size_t offset = 0;
        while (offset < data.size()) {
            auto count = ::write(fd, data.data() + offset, data.size() - offset);
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                ok = false;
                break;
            }
            offset += static_cast<size_t>(count);
        }
        if (::close(fd) != 0) {
            ok = false;
        }
        // Rename replaces a symlink itself, never its target, and preserves the old image on failure.
        if (ok) {
            fs::rename(temporary, directory / name, ec);
            ok = !ec;
        }
        if (!ok) {
            fs::remove(temporary, ec);
        }
        return ok ? image_status::success : image_status::write_failed;
    }
    std::vector<std::string> filesystem_image_store::list()
    {
        std::vector<std::string> result;
        std::error_code ec;
        fs::directory_iterator it(directory, ec);
        fs::directory_iterator end;
        while (!ec && it != end) {
            auto name = it->path().filename().string();
            auto type = it->symlink_status(ec);
            if (!ec && fs::is_regular_file(type) && valid_name(name)) {
                result.push_back(name);
            }
            it.increment(ec);
        }
        std::sort(result.begin(), result.end());
        return result;
    }
    image_status filesystem_image_store::remove(const std::string &name)
    {
        if (!valid_name(name)) {
            return image_status::invalid_image_name;
        }
        std::error_code ec;
        auto path = directory / name;
        auto type = fs::symlink_status(path, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) {
            return image_status::write_failed;
        }
        if (!fs::is_regular_file(type)) {
            return image_status::image_not_found;
        }
        if (::unlink(path.c_str()) == 0) {
            return image_status::success;
        }
        return errno == ENOENT ? image_status::image_not_found : image_status::write_failed;
    }
}  // namespace otw
