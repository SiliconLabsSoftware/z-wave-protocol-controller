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

#ifndef OTW_IMAGE_STORE_HPP
#define OTW_IMAGE_STORE_HPP

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace otw
{
    enum class image_status { success, invalid_image_name, image_too_large, write_failed, image_not_found };
    class image_store
    {
        public:
            static bool valid_name(const std::string &name);
            virtual ~image_store()                                                                = default;
            virtual image_status store(const std::string &name, const std::vector<uint8_t> &data) = 0;
            virtual std::vector<std::string> list()                                               = 0;
            virtual image_status remove(const std::string &name)                                  = 0;
            virtual size_t max_image_size() const                                                 = 0;
    };
    class filesystem_image_store : public image_store
    {
        public:
            // Construct during initialize(), after configuration has been loaded.
            filesystem_image_store(std::filesystem::path directory, size_t maximum);
            image_status store(const std::string &name, const std::vector<uint8_t> &data) override;
            std::vector<std::string> list() override;
            image_status remove(const std::string &name) override;
            size_t max_image_size() const override
            {
                return maximum;
            }

        private:
            std::filesystem::path directory;
            size_t maximum;
    };
}  // namespace otw

#endif  // OTW_IMAGE_STORE_HPP
