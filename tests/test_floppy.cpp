// Floppy image tests: create, detect, list, extract, add/remove and the
// raw boot-sector API. The floppy backend is LGPL core code, so these run in
// both MINDA_ENABLE_GPL=ON and OFF builds.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
#include "mindaiso.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

fs::path make_workdir()
{
    static std::mt19937_64 rng(std::random_device{}());
    fs::path dir = fs::temp_directory_path() /
                   ("mindaiso-floppy-" + std::to_string(rng()));
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path &path, const std::string &text)
{
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string read_text(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

std::vector<unsigned char> read_bytes(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(in),
                                      std::istreambuf_iterator<char>());
}

std::string lower(std::string s)
{
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

minda_status_t collect_entry(const minda_entry_t *e, void *user)
{
    auto *v = static_cast<std::vector<minda_entry_t> *>(user);
    v->push_back(*e);
    return MINDA_OK;
}

std::vector<minda_entry_t> list_image(const fs::path &path)
{
    std::vector<minda_entry_t> entries;
    minda_list_options_t opts = minda_list_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_list_contents(path.string().c_str(), &opts, &collect_entry,
                                &entries, &err) == MINDA_OK);
    return entries;
}

bool contains(const std::vector<minda_entry_t> &entries,
              const std::string &path)
{
    const std::string needle = lower(path);
    for (const minda_entry_t &e : entries) {
        if (lower(e.path) == needle) {
            return true;
        }
    }
    return false;
}

void cleanup(const fs::path &dir)
{
    std::error_code ec;
    for (const auto &e : fs::recursive_directory_iterator(dir, ec)) {
        fs::permissions(e.path(), fs::perms::owner_all,
                        fs::perm_options::add, ec);
    }
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::add, ec);
    fs::remove_all(dir, ec);
}

fs::path make_floppy(const fs::path &dir, const std::string &name,
                     minda_floppy_size_t size = MINDA_FLOPPY_1440K,
                     const char *label = "TESTFLOPPY")
{
    const fs::path path = dir / name;
    minda_create_floppy_options_t opts = minda_create_floppy_options_default();
    opts.size = size;
    opts.volume_label = label;
    opts.oem_name = "MINDAOS";
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_create_floppy(path.string().c_str(), &opts, &err);
    INFO(err.message);
    REQUIRE(st == MINDA_OK);
    return path;
}

} // namespace

TEST_CASE("create a 1.44M floppy and inspect it", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "disk.img");

    CHECK(fs::file_size(img) == 1474560);

    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_detect_format(img.string().c_str(), &fmt, &err) == MINDA_OK);
    CHECK(fmt == MINDA_FORMAT_FLOPPY);

    minda_image_t *image = nullptr;
    minda_open_options_t oopts = minda_open_options_default();
    REQUIRE(minda_image_open(img.string().c_str(), &oopts, &image, &err) ==
            MINDA_OK);
    minda_image_info_t info;
    REQUIRE(minda_image_get_info(image, &info, &err) == MINDA_OK);
    (void)minda_image_close(image);

    CHECK(info.format == MINDA_FORMAT_FLOPPY);
    CHECK(info.sector_size == 512);
    CHECK(info.sector_count == 2880);
    CHECK(std::string(info.volume_label) == "TESTFLOPPY");
    CHECK(std::string(info.system_id).rfind("FAT", 0) == 0);
    CHECK(std::string(info.application_id) == "MINDAOS");
    CHECK(info.is_bootable == 1);
    CHECK(list_image(img).empty());
    cleanup(dir);
}

TEST_CASE("add, list, extract and remove floppy files", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "disk.ima");

    write_text(dir / "hello.txt", "hello floppy\n");
    minda_edit_options_t eopts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "hello.txt").string().c_str(), "/hello.txt",
                           &eopts, &err) == MINDA_OK);
    auto entries = list_image(img);
    CHECK(contains(entries, "hello.txt"));

    write_text(dir / "readme.txt", "nested payload\n");
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "readme.txt").string().c_str(),
                           "/docs/readme.txt", &eopts, &err) == MINDA_OK);
    entries = list_image(img);
    CHECK(contains(entries, "docs"));
    CHECK(contains(entries, "docs/readme.txt"));

    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    REQUIRE(minda_extract_image(img.string().c_str(),
                                (dir / "out").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "hello.txt") == "hello floppy\n");
    CHECK(read_text(dir / "out" / "docs" / "readme.txt") == "nested payload\n");

    REQUIRE(minda_remove_file(img.string().c_str(), "/hello.txt", &eopts,
                              &err) == MINDA_OK);
    entries = list_image(img);
    CHECK_FALSE(contains(entries, "hello.txt"));

    REQUIRE(minda_remove_file(img.string().c_str(), "/docs", &eopts, &err) ==
            MINDA_OK);
    entries = list_image(img);
    CHECK_FALSE(contains(entries, "docs"));
    CHECK_FALSE(contains(entries, "docs/readme.txt"));
    cleanup(dir);
}

TEST_CASE("floppy add refuses duplicates unless overwrite is set", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "disk.img");

    write_text(dir / "a.txt", "first\n");
    write_text(dir / "b.txt", "second\n");
    minda_edit_options_t eopts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "a.txt").string().c_str(), "/same.txt",
                           &eopts, &err) == MINDA_OK);
    CHECK(minda_add_file(img.string().c_str(),
                         (dir / "b.txt").string().c_str(), "/same.txt", &eopts,
                         &err) == MINDA_E_ALREADY_EXISTS);

    eopts.overwrite_existing_entry = 1;
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "b.txt").string().c_str(), "/same.txt",
                           &eopts, &err) == MINDA_OK);
    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    REQUIRE(minda_extract_image(img.string().c_str(),
                                (dir / "out").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "same.txt") == "second\n");
    cleanup(dir);
}

TEST_CASE("floppy boot sector can be read and injected", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "boot.img");

    unsigned char original[MINDA_BOOT_SECTOR_SIZE];
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_read_boot_sector(img.string().c_str(), original, &err) ==
            MINDA_OK);
    CHECK(original[510] == 0x55);
    CHECK(original[511] == 0xAA);

    unsigned char sector[MINDA_BOOT_SECTOR_SIZE];
    std::fill(std::begin(sector), std::end(sector), 0x90);
    sector[0] = 0xEB;
    sector[1] = 0x3C;
    sector[2] = 0x90;
    sector[510] = 0x55;
    sector[511] = 0xAA;

    minda_boot_sector_options_t bopts = minda_boot_sector_options_default();
    bopts.preserve_bpb = 1;
    REQUIRE(minda_write_boot_sector(img.string().c_str(), sector, &bopts,
                                    &err) == MINDA_OK);
    unsigned char patched[MINDA_BOOT_SECTOR_SIZE];
    REQUIRE(minda_read_boot_sector(img.string().c_str(), patched, &err) ==
            MINDA_OK);
    CHECK(patched[0] == 0xEB);
    CHECK(patched[1] == 0x3C);
    CHECK(patched[2] == 0x90);
    CHECK(std::memcmp(patched + 3, original + 3, 59) == 0);
    CHECK(patched[510] == 0x55);
    CHECK(patched[511] == 0xAA);

    std::fill(std::begin(sector), std::end(sector), 0xAA);
    bopts.preserve_bpb = 0;
    REQUIRE(minda_write_boot_sector(img.string().c_str(), sector, &bopts,
                                    &err) == MINDA_OK);
    REQUIRE(minda_read_boot_sector(img.string().c_str(), patched, &err) ==
            MINDA_OK);
    CHECK(std::memcmp(patched + 3, sector + 3, 59) == 0);
    cleanup(dir);
}

TEST_CASE("create all standard floppy sizes", "[floppy]")
{
    const fs::path dir = make_workdir();
    struct Case {
        minda_floppy_size_t size;
        std::uint64_t bytes;
        std::uint64_t sectors;
    };
    const Case cases[] = {
        {MINDA_FLOPPY_360K, 368640, 720},
        {MINDA_FLOPPY_720K, 737280, 1440},
        {MINDA_FLOPPY_1200K, 1228800, 2400},
        {MINDA_FLOPPY_1440K, 1474560, 2880},
        {MINDA_FLOPPY_2880K, 2949120, 5760},
    };
    for (const Case &c : cases) {
        const fs::path img = make_floppy(dir, "disk.img", c.size, "SIZETEST");
        CHECK(fs::file_size(img) == c.bytes);
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        minda_error_t err;
        minda_error_clear(&err);
        REQUIRE(minda_detect_format(img.string().c_str(), &fmt, &err) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_FLOPPY);
        minda_image_t *image = nullptr;
        minda_open_options_t oopts = minda_open_options_default();
        REQUIRE(minda_image_open(img.string().c_str(), &oopts, &image, &err) ==
                MINDA_OK);
        minda_image_info_t info;
        REQUIRE(minda_image_get_info(image, &info, &err) == MINDA_OK);
        (void)minda_image_close(image);
        CHECK(info.sector_count == c.sectors);
        fs::remove(img);
    }
    cleanup(dir);
}

TEST_CASE("floppy detection from memory", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "mem.img");
    const std::vector<unsigned char> bytes = read_bytes(img);
    REQUIRE(bytes.size() == 1474560);
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    REQUIRE(minda_detect_format_from_memory(bytes.data(), bytes.size(), &fmt) ==
            MINDA_OK);
    CHECK(fmt == MINDA_FORMAT_FLOPPY);
    cleanup(dir);
}

TEST_CASE("invalid and overwrite floppy handling", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path junk = dir / "junk.img";
    {
        std::ofstream out(junk, std::ios::binary);
        std::vector<char> zeros(1474560, 0);
        out.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
    }
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_detect_format_lenient(junk.string().c_str(), &fmt, &err) ==
          MINDA_OK);
    CHECK(fmt == MINDA_FORMAT_UNKNOWN);
    CHECK(minda_detect_format(junk.string().c_str(), &fmt, &err) ==
          MINDA_E_UNRECOGNIZED_FORMAT);

    const fs::path img = make_floppy(dir, "disk.img");
    minda_create_floppy_options_t opts = minda_create_floppy_options_default();
    opts.overwrite = 0;
    CHECK(minda_create_floppy(img.string().c_str(), &opts, &err) ==
          MINDA_E_ALREADY_EXISTS);
    opts.overwrite = 1;
    CHECK(minda_create_floppy(img.string().c_str(), &opts, &err) == MINDA_OK);
    cleanup(dir);
}

TEST_CASE("floppy FAT type constraints and path filters", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = dir / "fat.img";
    minda_error_t err;
    minda_error_clear(&err);

    minda_create_floppy_options_t opts = minda_create_floppy_options_default();
    opts.size = MINDA_FLOPPY_1440K;
    opts.fat_bits = 16;
    opts.overwrite = 1;
    CHECK(minda_create_floppy(img.string().c_str(), &opts, &err) ==
          MINDA_E_UNSUPPORTED_FEATURE);
    CHECK_FALSE(fs::exists(img));

    opts.fat_bits = 12;
    REQUIRE(minda_create_floppy(img.string().c_str(), &opts, &err) == MINDA_OK);
    minda_image_t *image = nullptr;
    minda_open_options_t oopts = minda_open_options_default();
    REQUIRE(minda_image_open(img.string().c_str(), &oopts, &image, &err) ==
            MINDA_OK);
    minda_image_info_t info;
    REQUIRE(minda_image_get_info(image, &info, &err) == MINDA_OK);
    (void)minda_image_close(image);
    CHECK(std::string(info.system_id) == "FAT12");

    write_text(dir / "root.txt", "root\n");
    write_text(dir / "deep.txt", "deep\n");
    minda_edit_options_t eopts = minda_edit_options_default();
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "root.txt").string().c_str(), "/root.txt",
                           &eopts, &err) == MINDA_OK);
    REQUIRE(minda_add_file(img.string().c_str(),
                           (dir / "deep.txt").string().c_str(),
                           "/docs/deep.txt", &eopts, &err) == MINDA_OK);

    minda_list_options_t lopts = minda_list_options_default();
    lopts.subtree = "/docs";
    std::vector<minda_entry_t> entries;
    REQUIRE(minda_list_contents(img.string().c_str(), &lopts, &collect_entry,
                                &entries, &err) == MINDA_OK);
    CHECK(contains(entries, "docs/deep.txt"));
    CHECK_FALSE(contains(entries, "root.txt"));

    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    xopts.path_filter = "/docs";
    REQUIRE(minda_extract_image(img.string().c_str(),
                                (dir / "filtered").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(fs::exists(dir / "filtered" / "docs" / "deep.txt"));
    CHECK_FALSE(fs::exists(dir / "filtered" / "root.txt"));
    cleanup(dir);
}

TEST_CASE("add a host directory tree to a floppy", "[floppy]")
{
    const fs::path dir = make_workdir();
    const fs::path img = make_floppy(dir, "tree.img");
    const fs::path tree = dir / "tree";
    fs::create_directories(tree / "sub");
    write_text(tree / "top.txt", "top\n");
    write_text(tree / "sub" / "nested.txt", "nested\n");

    minda_edit_options_t eopts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_add_file(img.string().c_str(), tree.string().c_str(), "/",
                           &eopts, &err) == MINDA_OK);
    auto entries = list_image(img);
    CHECK(contains(entries, "top.txt"));
    CHECK(contains(entries, "sub"));
    CHECK(contains(entries, "sub/nested.txt"));

    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    REQUIRE(minda_extract_image(img.string().c_str(),
                                (dir / "out").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "top.txt") == "top\n");
    CHECK(read_text(dir / "out" / "sub" / "nested.txt") == "nested\n");
    cleanup(dir);
}
