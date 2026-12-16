// ISO filesystem tests: master a real ISO (via the C helper) and exercise
// list/extract/add/remove through the public API.
//
// Only compiled when MINDA_ENABLE_GPL=ON (libisofs editor is present).
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindaiso.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;

extern "C" int minda_test_master_iso(const char *iso_path,
                                     const char *const *host_paths, int count);

namespace {

fs::path make_workdir()
{
    static std::mt19937_64 rng(std::random_device{}());
    fs::path dir = fs::temp_directory_path() /
                   ("mindaiso-fs-" + std::to_string(rng()));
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

void master_iso(const fs::path &iso, const std::vector<fs::path> &host_paths)
{
    std::vector<std::string> owned;
    std::vector<const char *> ptrs;
    owned.reserve(host_paths.size());
    ptrs.reserve(host_paths.size());
    for (const fs::path &p : host_paths) {
        owned.push_back(p.string());
    }
    for (const std::string &s : owned) {
        ptrs.push_back(s.c_str());
    }
    REQUIRE(minda_test_master_iso(iso.string().c_str(), ptrs.data(),
                                  static_cast<int>(ptrs.size())) == 0);
}

struct Listing {
    std::vector<std::string> paths;
};

minda_status_t collect(const minda_entry_t *e, void *user)
{
    auto *l = static_cast<Listing *>(user);
    l->paths.emplace_back(e->path);
    return MINDA_OK;
}

bool contains(const Listing &l, const std::string &path)
{
    for (const std::string &p : l.paths) {
        if (p == path) {
            return true;
        }
    }
    return false;
}

Listing list_iso(const fs::path &iso)
{
    Listing l;
    minda_list_options_t opts = minda_list_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_list_contents(iso.string().c_str(), &opts, &collect, &l,
                                &err) == MINDA_OK);
    return l;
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

} // namespace

TEST_CASE("list and extract a real ISO", "[iso]")
{
    const fs::path dir = make_workdir();
    write_text(dir / "base.txt", "hello mindaiso\n");
    fs::create_directories(dir / "sub");
    write_text(dir / "sub" / "nested.txt", "nested payload\n");
    master_iso(dir / "test.iso", {dir / "base.txt", dir / "sub"});

    const Listing l = list_iso(dir / "test.iso");
    CHECK(contains(l, "base.txt"));
    CHECK(contains(l, "sub/nested.txt"));

    minda_extract_options_t eopts = minda_extract_options_default();
    eopts.overwrite = 1;
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_extract_image((dir / "test.iso").string().c_str(),
                                (dir / "out").string().c_str(), &eopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "base.txt") == "hello mindaiso\n");
    CHECK(read_text(dir / "out" / "sub" / "nested.txt") == "nested payload\n");
    cleanup(dir);
}

TEST_CASE("add file to an ISO (with parent creation)", "[iso]")
{
    const fs::path dir = make_workdir();
    write_text(dir / "base.txt", "base\n");
    master_iso(dir / "test.iso", {dir / "base.txt"});

    write_text(dir / "added.txt", "added file\n");
    minda_edit_options_t eopts = minda_edit_options_default();
    eopts.create_parents = 1;
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_add_file((dir / "test.iso").string().c_str(),
                                       (dir / "added.txt").string().c_str(),
                                       "/added.txt", &eopts, &err);
    INFO(err.message);
    REQUIRE(st == MINDA_OK);

    Listing l = list_iso(dir / "test.iso");
    CHECK(contains(l, "base.txt"));
    CHECK(contains(l, "added.txt"));

    write_text(dir / "deep.txt", "deep file\n");
    REQUIRE(minda_add_file((dir / "test.iso").string().c_str(),
                           (dir / "deep.txt").string().c_str(),
                           "/docs/deep.txt", &eopts, &err) == MINDA_OK);
    l = list_iso(dir / "test.iso");
    CHECK(contains(l, "docs/deep.txt"));

    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    REQUIRE(minda_extract_image((dir / "test.iso").string().c_str(),
                                (dir / "out").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "added.txt") == "added file\n");
    CHECK(read_text(dir / "out" / "docs" / "deep.txt") == "deep file\n");
    cleanup(dir);
}

TEST_CASE("remove file from an ISO", "[iso]")
{
    const fs::path dir = make_workdir();
    write_text(dir / "base.txt", "base\n");
    write_text(dir / "keep.txt", "keep\n");
    master_iso(dir / "test.iso", {dir / "base.txt", dir / "keep.txt"});

    minda_edit_options_t eopts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_remove_file((dir / "test.iso").string().c_str(),
                                          "/base.txt", &eopts, &err);
    INFO(err.message);
    REQUIRE(st == MINDA_OK);

    const Listing l = list_iso(dir / "test.iso");
    CHECK_FALSE(contains(l, "base.txt"));
    CHECK(contains(l, "keep.txt"));
    cleanup(dir);
}

TEST_CASE("add refuses duplicates unless overwrite is set", "[iso]")
{
    const fs::path dir = make_workdir();
    write_text(dir / "base.txt", "base\n");
    master_iso(dir / "test.iso", {dir / "base.txt"});

    write_text(dir / "other.txt", "other\n");
    minda_edit_options_t eopts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_add_file((dir / "test.iso").string().c_str(),
                         (dir / "other.txt").string().c_str(), "/base.txt",
                         &eopts, &err) == MINDA_E_ALREADY_EXISTS);

    eopts.overwrite_existing_entry = 1;
    minda_status_t st = minda_add_file((dir / "test.iso").string().c_str(),
                                       (dir / "other.txt").string().c_str(),
                                       "/base.txt", &eopts, &err);
    INFO(err.message);
    REQUIRE(st == MINDA_OK);

    minda_extract_options_t xopts = minda_extract_options_default();
    xopts.overwrite = 1;
    REQUIRE(minda_extract_image((dir / "test.iso").string().c_str(),
                                (dir / "out").string().c_str(), &xopts,
                                &err) == MINDA_OK);
    CHECK(read_text(dir / "out" / "base.txt") == "other\n");
    cleanup(dir);
}
