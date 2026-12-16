// Unit tests for status codes, version and format helpers.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindaiso.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>

TEST_CASE("version string and ABI", "[status]")
{
    REQUIRE(minda_version_string() != nullptr);
    CHECK(std::strcmp(minda_version_string(), MINDAISO_VERSION_STRING) == 0);
    CHECK(minda_abi_version() == MINDAISO_ABI_VERSION);
}

TEST_CASE("status strings are stable and non-NULL", "[status]")
{
    CHECK(std::strcmp(minda_status_string(MINDA_OK), "ok") == 0);
    CHECK(std::strcmp(minda_status_string(MINDA_E_IO), "io-error") == 0);
    CHECK(std::strcmp(minda_status_string(MINDA_E_UNRECOGNIZED_FORMAT),
                      "unrecognized-format") == 0);
}

TEST_CASE("status_is_error distinguishes OK", "[status]")
{
    CHECK(minda_status_is_error(MINDA_OK) == 0);
    CHECK(minda_status_is_error(MINDA_E_IO) == 1);
    CHECK(minda_status_is_error(MINDA_E_INTERNAL) == 1);
}

TEST_CASE("error struct clear", "[status]")
{
    minda_error_t err;
    err.code = MINDA_E_IO;
    std::strncpy(err.message, "boom", sizeof err.message);
    std::strncpy(err.context, "ctx", sizeof err.context);

    minda_error_clear(&err);
    CHECK(err.code == MINDA_OK);
    CHECK(err.message[0] == '\0');
    CHECK(err.context[0] == '\0');

    // NULL is a no-op, not a crash.
    minda_error_clear(nullptr);
}

TEST_CASE("format names round-trip", "[status]")
{
    for (int f = 1; f < static_cast<int>(MINDA_FORMAT_COUNT); ++f) {
        const minda_format_t fmt = static_cast<minda_format_t>(f);
        const char *name = minda_format_name(fmt);
        REQUIRE(name != nullptr);
        CHECK(minda_format_from_name(name) == fmt);
    }
    CHECK(minda_format_from_name("not-a-format") == MINDA_FORMAT_UNKNOWN);
    CHECK(minda_format_from_name(nullptr) == MINDA_FORMAT_UNKNOWN);
}

TEST_CASE("format capabilities", "[status]")
{
    CHECK((minda_format_capabilities(MINDA_FORMAT_ISO) & MINDA_CAP_READ) != 0);
    CHECK((minda_format_capabilities(MINDA_FORMAT_ISO) & MINDA_CAP_EDIT) != 0);
    CHECK((minda_format_capabilities(MINDA_FORMAT_DAA) & MINDA_CAP_CONVERT) != 0);
    CHECK((minda_format_capabilities(MINDA_FORMAT_DAA) & MINDA_CAP_EDIT) == 0);
    CHECK(minda_format_capabilities(MINDA_FORMAT_UNKNOWN) == MINDA_CAP_NONE);
}

TEST_CASE("progress stage names", "[status]")
{
    CHECK(std::strcmp(minda_progress_stage_name(MINDA_STAGE_CONVERT),
                      "convert") == 0);
}
