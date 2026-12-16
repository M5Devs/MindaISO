// Unit tests for format auto-detection (magic bytes).
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindaiso.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

// A throwaway directory unique to this translation unit.
fs::path scratch_dir()
{
    const fs::path dir = fs::temp_directory_path() / "mindaiso_tests_detect";
    fs::create_directories(dir);
    return dir;
}

void write_bytes(const fs::path &path, const std::vector<std::uint8_t> &bytes)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

// Build a minimal buffer with a valid ISO9660 Primary Volume Descriptor at
// sector 16 (offset 0x8000).
std::vector<std::uint8_t> make_iso()
{
    std::vector<std::uint8_t> buf(0x8000 + 2048, 0);
    buf[0x8000] = 0x01;                    // volume descriptor type: primary
    const char id[] = "CD001";
    for (int i = 0; i < 5; ++i) {
        buf[0x8001 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(id[i]);
    }
    buf[0x8006] = 0x01;                    // version
    return buf;
}

std::vector<std::uint8_t> make_daa()
{
    std::vector<std::uint8_t> buf(64, 0);
    buf[0] = 'D';
    buf[1] = 'A';
    buf[2] = 'A';
    return buf;
}

std::vector<std::uint8_t> make_cdi()
{
    std::vector<std::uint8_t> buf(64, 0);
    buf[0] = 0x01;
    buf[4] = 0x02;  // DiscJuggler v2
    return buf;
}

std::vector<std::uint8_t> make_nrg()
{
    std::vector<std::uint8_t> buf(4096, 0);
    const char sig[] = "NER5";
    for (int i = 0; i < 4; ++i) {
        buf[buf.size() - 12 + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(sig[i]);
    }
    return buf;
}

std::vector<std::uint8_t> make_uif()
{
    std::vector<std::uint8_t> buf(4096, 0);
    const char sig[] = "bbis";
    for (int i = 0; i < 4; ++i) {
        buf[buf.size() - 64 + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(sig[i]);
    }
    return buf;
}

std::vector<std::uint8_t> make_unknown()
{
    return std::vector<std::uint8_t>(512, 0xAB);
}

} // namespace

TEST_CASE("detect ISO from a real file", "[detect]")
{
    const fs::path p = scratch_dir() / "sample.iso";
    write_bytes(p, make_iso());

    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(minda_detect_format(p.string().c_str(), &fmt, &err) == MINDA_OK);
    CHECK(fmt == MINDA_FORMAT_ISO);
}

TEST_CASE("detect DAA, CDI, NRG and UIF from files", "[detect]")
{
    struct Case {
        const char *name;
        std::vector<std::uint8_t> bytes;
        minda_format_t expected;
    };
    const std::vector<Case> cases = {
        {"sample.daa", make_daa(), MINDA_FORMAT_DAA},
        {"sample.cdi", make_cdi(), MINDA_FORMAT_CDI},
        {"sample.nrg", make_nrg(), MINDA_FORMAT_NRG},
        {"sample.uif", make_uif(), MINDA_FORMAT_UIF},
    };

    for (const Case &c : cases) {
        const fs::path p = scratch_dir() / c.name;
        write_bytes(p, c.bytes);
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        minda_error_t err;
        minda_error_clear(&err);
        INFO("file: " << c.name);
        REQUIRE(minda_detect_format(p.string().c_str(), &fmt, &err) == MINDA_OK);
        CHECK(fmt == c.expected);
    }
}

TEST_CASE("strict detection rejects unknown data", "[detect]")
{
    const fs::path p = scratch_dir() / "garbage.bin";
    write_bytes(p, make_unknown());

    minda_format_t fmt = MINDA_FORMAT_ISO;
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_detect_format(p.string().c_str(), &fmt, &err) ==
          MINDA_E_UNRECOGNIZED_FORMAT);
    CHECK(fmt == MINDA_FORMAT_UNKNOWN);
    CHECK(err.code == MINDA_E_UNRECOGNIZED_FORMAT);
}

TEST_CASE("lenient detection returns OK with UNKNOWN", "[detect]")
{
    const fs::path p = scratch_dir() / "garbage2.bin";
    write_bytes(p, make_unknown());

    minda_format_t fmt = MINDA_FORMAT_ISO;
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_detect_format_lenient(p.string().c_str(), &fmt, &err) == MINDA_OK);
    CHECK(fmt == MINDA_FORMAT_UNKNOWN);
}

TEST_CASE("detection rejects NULL arguments", "[detect]")
{
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    CHECK(minda_detect_format(nullptr, &fmt, nullptr) == MINDA_E_INVALID_ARG);
    CHECK(minda_detect_format("x", nullptr, nullptr) == MINDA_E_INVALID_ARG);
}

TEST_CASE("detection reports IO error for missing file", "[detect]")
{
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_detect_format("/nonexistent/path/nope.iso", &fmt, &err) ==
          MINDA_E_IO);
    CHECK(err.code == MINDA_E_IO);
}

TEST_CASE("detection from memory", "[detect]")
{
    SECTION("ISO") {
        const auto buf = make_iso();
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_ISO);
    }
    SECTION("DAA") {
        const auto buf = make_daa();
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_DAA);
    }
    SECTION("CDI") {
        const auto buf = make_cdi();
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_CDI);
    }
    SECTION("NRG trailer") {
        const auto buf = make_nrg();
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_NRG);
    }
    SECTION("UIF trailer") {
        const auto buf = make_uif();
        minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_UIF);
    }
    SECTION("unknown") {
        const auto buf = make_unknown();
        minda_format_t fmt = MINDA_FORMAT_ISO;
        REQUIRE(minda_detect_format_from_memory(buf.data(), buf.size(), &fmt) ==
                MINDA_OK);
        CHECK(fmt == MINDA_FORMAT_UNKNOWN);
    }
}
