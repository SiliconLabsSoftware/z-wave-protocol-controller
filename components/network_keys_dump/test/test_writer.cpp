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

#include <filesystem>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "crypto_mock.hpp"
#include "network_keys_dump_impl.hpp"

namespace
{
    class WriterTest : public ::testing::Test
    {
        protected:
            ::testing::StrictMock<crypto::test::CryptoMock> crypto;
            network_keys_dump::NetworkKeysDump dump {crypto};
            std::string root;

            void SetUp() override
            {
                char path[] = "/tmp/zpc-dump-XXXXXX";
                ASSERT_NE(nullptr, mkdtemp(path));
                root = path;
            }

            void TearDown() override
            {
                std::filesystem::remove_all(root);
            }

            static mode_t mode_of(const std::string &path)
            {
                struct stat st {};
                EXPECT_EQ(0, lstat(path.c_str(), &st));
                return st.st_mode & 07777;
            }
    };
}  // namespace

// A successful write creates the file mode 0600 and any missing parent mode 0700.
TEST_F(WriterTest, WritesFileAndCreatesParent)
{
    const std::string path = root + "/nested/keys.bin";
    const uint8_t data[]   = {0x01, 0x02, 0x03};

    ASSERT_EQ(SL_STATUS_OK, dump.write_network_keys_dump(path, data, sizeof(data)));
    EXPECT_EQ(0700, mode_of(root + "/nested"));
    EXPECT_EQ(0600, mode_of(path));

    std::ifstream input(path, std::ios::binary);
    std::vector<uint8_t> read(std::istreambuf_iterator<char>(input), {});
    EXPECT_EQ(std::vector<uint8_t>(data, data + sizeof(data)), read);
    EXPECT_FALSE(std::filesystem::exists(path + ".tmp"));
}

// A world-writable parent is refused.
TEST_F(WriterTest, RejectsWorldWritableParent)
{
    const std::string dir = root + "/open";
    std::filesystem::create_directory(dir);
    std::filesystem::permissions(dir, std::filesystem::perms::owner_all | std::filesystem::perms::group_all | std::filesystem::perms::others_all);
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(dir + "/keys.bin", data, sizeof(data)));
}

// A symlinked parent is refused.
TEST_F(WriterTest, RejectsSymlinkedParent)
{
    std::filesystem::create_directory(root + "/real");
    std::filesystem::create_symlink(root + "/real", root + "/link");
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(root + "/link/keys.bin", data, sizeof(data)));
}

// An empty path is rejected.
TEST_F(WriterTest, RejectsEmptyPath)
{
    const uint8_t data[] = {0x01};
    EXPECT_EQ(SL_STATUS_INVALID_PARAMETER, dump.write_network_keys_dump("", data, sizeof(data)));
}

// A null buffer with a non-zero length is rejected.
TEST_F(WriterTest, RejectsNullData)
{
    EXPECT_EQ(SL_STATUS_NULL_POINTER, dump.write_network_keys_dump(root + "/keys.bin", nullptr, 1));
}

// A regular leftover temporary file is removed and the write succeeds.
TEST_F(WriterTest, ReplacesStaleTempFile)
{
    const std::string path = root + "/keys.bin";
    {
        std::ofstream stale(path + ".tmp");
        stale << "stale";
    }
    const uint8_t data[] = {0x0a};

    ASSERT_EQ(SL_STATUS_OK, dump.write_network_keys_dump(path, data, sizeof(data)));
    std::ifstream input(path, std::ios::binary);
    std::vector<uint8_t> read(std::istreambuf_iterator<char>(input), {});
    EXPECT_EQ(std::vector<uint8_t>(data, data + sizeof(data)), read);
}

// A symlinked temporary file is refused.
TEST_F(WriterTest, RejectsSymlinkedTempFile)
{
    const std::string path = root + "/keys.bin";
    std::filesystem::create_symlink(root + "/elsewhere", path + ".tmp");
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(path, data, sizeof(data)));
}

// A path with no directory writes into the current directory.
TEST_F(WriterTest, WritesRelativePathInCurrentDirectory)
{
    const auto previous = std::filesystem::current_path();
    std::filesystem::current_path(root);
    const uint8_t data[] = {0x01};

    const sl_status_t status = dump.write_network_keys_dump("keys.bin", data, sizeof(data));
    std::filesystem::current_path(previous);

    ASSERT_EQ(SL_STATUS_OK, status);
    EXPECT_EQ(0600, mode_of(root + "/keys.bin"));
}

// A path directly under "/" is refused. macOS returns EPERM and Linux returns EACCES.
TEST_F(WriterTest, RejectsPathOnFilesystemRoot)
{
    const uint8_t data[]   = {0x01};
    const std::string path = "/zpc-gh305-should-not-exist.bin";

    const sl_status_t status = dump.write_network_keys_dump(path, data, sizeof(data));
    if (status == SL_STATUS_OK) {
        std::filesystem::remove(path);
        std::filesystem::remove(path + ".tmp");
    }
    EXPECT_THAT(status, ::testing::AnyOf(SL_STATUS_PERMISSION, SL_STATUS_FAIL));
    EXPECT_FALSE(std::filesystem::exists(path));
}

// Opening the temporary file is refused when the parent directory is not writable.
TEST_F(WriterTest, RejectsOpenWithoutWritePermission)
{
    const std::string locked = root + "/locked";
    std::filesystem::create_directory(locked);
    std::filesystem::permissions(locked, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(locked + "/keys.bin", data, sizeof(data)));
    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
}

// A parent that is a regular file is refused.
TEST_F(WriterTest, RejectsNonDirectoryParent)
{
    const std::string parent = root + "/not-a-directory";
    {
        std::ofstream file(parent);
        file << "x";
    }
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_FAIL, dump.write_network_keys_dump(parent + "/keys.bin", data, sizeof(data)));
}

// A parent without search permission cannot be created under.
TEST_F(WriterTest, RejectsParentThatCannotBeStatted)
{
    const std::string hidden = root + "/hidden";
    std::filesystem::create_directory(hidden);
    std::filesystem::permissions(hidden, std::filesystem::perms::none);
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_FAIL, dump.write_network_keys_dump(hidden + "/missing/keys.bin", data, sizeof(data)));
    std::filesystem::permissions(hidden, std::filesystem::perms::owner_all);
}

// mkdir of a child is refused when the parent is not writable, including a deeper missing path.
TEST_F(WriterTest, RejectsMkdirWithoutWritePermission)
{
    const std::string locked = root + "/locked";
    std::filesystem::create_directory(locked);
    std::filesystem::permissions(locked, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(locked + "/child/keys.bin", data, sizeof(data)));
    EXPECT_EQ(SL_STATUS_PERMISSION, dump.write_network_keys_dump(locked + "/a/b/keys.bin", data, sizeof(data)));
    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
}

// A directory left at the temporary path is not a regular file and is refused.
TEST_F(WriterTest, RejectsNonRegularTempFile)
{
    const std::string path = root + "/keys.bin";
    std::filesystem::create_directory(path + ".tmp");
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_FAIL, dump.write_network_keys_dump(path, data, sizeof(data)));
}

#if defined(UF_IMMUTABLE)
// Replacing the temporary file fails when the file cannot be unlinked.
TEST_F(WriterTest, RejectsImmutableTempFile)
{
    const std::string path = root + "/keys.bin";
    const std::string tmp  = path + ".tmp";
    {
        std::ofstream stale(tmp);
        stale << "stale";
    }
    ASSERT_EQ(0, chflags(tmp.c_str(), UF_IMMUTABLE));
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_FAIL, dump.write_network_keys_dump(path, data, sizeof(data)));
    ASSERT_EQ(0, chflags(tmp.c_str(), 0));
}
#endif

// Renaming onto an existing directory fails and the temporary file is removed.
TEST_F(WriterTest, RejectsRenameOntoDirectory)
{
    const std::string path = root + "/keys.bin";
    std::filesystem::create_directory(path);
    {
        std::ofstream occupant(path + "/occupant");
        occupant << "x";
    }
    const uint8_t data[] = {0x01};

    EXPECT_EQ(SL_STATUS_FAIL, dump.write_network_keys_dump(path, data, sizeof(data)));
    EXPECT_FALSE(std::filesystem::exists(path + ".tmp"));
}

// A zero-length buffer is a valid empty dump.
TEST_F(WriterTest, WritesEmptyPayload)
{
    const std::string path = root + "/keys.bin";

    ASSERT_EQ(SL_STATUS_OK, dump.write_network_keys_dump(path, nullptr, 0));
    EXPECT_EQ(0, std::filesystem::file_size(path));
}
