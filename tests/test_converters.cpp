// Converter tests: build minimal but format-faithful fixtures in a temp dir,
// convert them through the public API and compare the recovered ISO bytes.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindaiso.h"

#include <catch2/catch_test_macros.hpp>

#include <zlib.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

fs::path make_workdir()
{
    static std::mt19937_64 rng(std::random_device{}());
    fs::path dir = fs::temp_directory_path() /
                   ("mindaiso-conv-" + std::to_string(rng()));
    fs::create_directories(dir);
    return dir;
}

void put_file(const fs::path &path, const Bytes &data)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(data.data()),
              static_cast<std::streamsize>(data.size()));
}

void put_text(const fs::path &path, const std::string &text)
{
    std::ofstream out(path, std::ios::binary);
    out << text;
}

Bytes get_file(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in),
                 std::istreambuf_iterator<char>());
}

void put_le32(Bytes &b, std::size_t at, std::uint32_t v)
{
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
    b[at + 2] = static_cast<std::uint8_t>(v >> 16);
    b[at + 3] = static_cast<std::uint8_t>(v >> 24);
}

void put_le64(Bytes &b, std::size_t at, std::uint64_t v)
{
    put_le32(b, at, static_cast<std::uint32_t>(v));
    put_le32(b, at + 4, static_cast<std::uint32_t>(v >> 32));
}

void put_be32(Bytes &b, std::size_t at, std::uint32_t v)
{
    b[at] = static_cast<std::uint8_t>(v >> 24);
    b[at + 1] = static_cast<std::uint8_t>(v >> 16);
    b[at + 2] = static_cast<std::uint8_t>(v >> 8);
    b[at + 3] = static_cast<std::uint8_t>(v);
}

Bytes make_payload(int sectors)
{
    Bytes b(static_cast<std::size_t>(sectors) * 2048u, 0);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>((i * 7u + 3u) & 0xffu);
    }
    const std::size_t pvd = 16u * 2048u;
    b[pvd] = 0x01;
    std::memcpy(&b[pvd + 1], "CD001", 5);
    put_le32(b, pvd + 80, static_cast<std::uint32_t>(sectors));
    return b;
}

Bytes deflate_raw(const std::uint8_t *data, std::size_t len)
{
    z_stream z{};
    REQUIRE(deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -15, 8,
                         Z_DEFAULT_STRATEGY) == Z_OK);
    Bytes out(len * 2 + 1024);
    Bytes in(data, data + len);
    z.next_in = in.data();
    z.avail_in = static_cast<uInt>(len);
    z.next_out = out.data();
    z.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&z, Z_FINISH) == Z_STREAM_END);
    out.resize(z.total_out);
    deflateEnd(&z);
    return out;
}

Bytes zlib_compress(const std::uint8_t *data, std::size_t len)
{
    z_stream z{};
    REQUIRE(deflateInit(&z, Z_DEFAULT_COMPRESSION) == Z_OK);
    Bytes out(len * 2 + 1024);
    Bytes in(data, data + len);
    z.next_in = in.data();
    z.avail_in = static_cast<uInt>(len);
    z.next_out = out.data();
    z.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&z, Z_FINISH) == Z_STREAM_END);
    out.resize(z.total_out);
    deflateEnd(&z);
    return out;
}

Bytes raw2352(const Bytes &payload)
{
    const std::size_t sectors = payload.size() / 2048u;
    Bytes out(sectors * 2352u, 0);
    for (std::size_t s = 0; s < sectors; ++s) {
        std::uint8_t *sec = &out[s * 2352u];
        sec[0] = 0x00;
        std::memset(sec + 1, 0xFF, 10);
        sec[11] = 0x00;
        sec[15] = 0x01; // Mode 1
        std::memcpy(sec + 16, &payload[s * 2048u], 2048);
    }
    return out;
}

void append(Bytes &dst, const Bytes &src)
{
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_lit(Bytes &dst, const char *lit)
{
    const std::size_t n = std::strlen(lit);
    dst.insert(dst.end(), lit, lit + n);
}

minda_status_t convert(const fs::path &src, const fs::path &dst,
                       minda_error_t *err)
{
    minda_convert_options_t opts = minda_convert_options_default();
    opts.overwrite = 1;
    return minda_convert_to_iso(src.string().c_str(), dst.string().c_str(),
                                &opts, err);
}

} // namespace

TEST_CASE("BIN/CUE converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    put_file(dir / "disc.bin", raw2352(payload));
    put_text(dir / "disc.cue",
             "FILE \"disc.bin\" BINARY\n"
             "  TRACK 01 MODE1/2352\n"
             "    INDEX 01 00:00:00\n");

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.bin", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("NRG converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);

    Bytes nrg;
    append_lit(nrg, "DAOI");
    Bytes len(4);
    put_be32(len, 0, static_cast<std::uint32_t>(payload.size()));
    append(nrg, len);
    append(nrg, payload);
    append_lit(nrg, "NER5");
    Bytes off(8, 0);
    append(nrg, off);
    put_file(dir / "disc.nrg", nrg);

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.nrg", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("MDF/MDS converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    put_file(dir / "disc.mdf", raw2352(payload));
    put_text(dir / "disc.mds", "MEDIA DESCRIPTOR");

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.mdf", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("CDI converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);

    Bytes cdi = {0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00};
    append(cdi, raw2352(payload));
    put_file(dir / "disc.cdi", cdi);

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.cdi", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("DAA v1.00 (deflate) converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    const std::size_t chunk = 65536;
    const std::size_t count = payload.size() / chunk;
    REQUIRE(count == 2);

    Bytes compressed;
    Bytes index;
    for (std::size_t i = 0; i < count; ++i) {
        Bytes c = deflate_raw(&payload[i * chunk], chunk);
        const std::uint32_t clen = static_cast<std::uint32_t>(c.size());
        index.push_back(static_cast<std::uint8_t>((clen >> 16) & 0xffu));
        index.push_back(static_cast<std::uint8_t>(clen & 0xffu));
        index.push_back(static_cast<std::uint8_t>((clen >> 8) & 0xffu));
        append(compressed, c);
    }

    Bytes daa(76, 0);
    std::memcpy(daa.data(), "DAA", 3);
    put_le32(daa, 16, 76);
    put_le32(daa, 20, 0x100);
    put_le32(daa, 24, 76 + static_cast<std::uint32_t>(index.size()));
    put_le32(daa, 28, 1);
    put_le32(daa, 36, static_cast<std::uint32_t>(chunk));
    put_le64(daa, 40, payload.size());
    put_le64(daa, 48, 76 + index.size() + compressed.size());
    append(daa, index);
    append(daa, compressed);
    put_file(dir / "disc.daa", daa);

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.daa", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("DAA v1.10 (stored chunks) converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    const std::size_t count = 2;
    const unsigned bitsize = 17; // bit length of 65536
    const std::size_t idx_bytes = (count * bitsize + 7) / 8; // 5

    std::uint64_t bits = 0;
    unsigned nbits = 0;
    for (std::size_t i = 0; i < count; ++i) {
        bits |= static_cast<std::uint64_t>(65531) << nbits; // chunksize - 5
        nbits += bitsize;
    }
    Bytes index(idx_bytes, 0);
    for (std::size_t i = 0; i < idx_bytes; ++i) {
        index[i] = static_cast<std::uint8_t>((bits >> (i * 8)) & 0xffu);
    }

    Bytes daa(76, 0);
    std::memcpy(daa.data(), "DAA", 3);
    put_le32(daa, 16, 76);
    put_le32(daa, 20, 0x110);
    put_le32(daa, 24, 76 + static_cast<std::uint32_t>(index.size()));
    put_le32(daa, 28, 1);
    put_le32(daa, 36, 4); // (4 & 0xfff) << 14 == 65536
    put_le64(daa, 40, payload.size());
    put_le64(daa, 48, 76 + index.size() + payload.size());
    daa[56 + 5] = 0; // bittype = 0, bitsize computed from chunk size
    append(daa, index);
    append(daa, payload);
    put_file(dir / "disc.daa", daa);

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.daa", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("UIF (raw + zlib blocks) converts to ISO", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    const std::size_t half = payload.size() / 2;

    Bytes block1(payload.begin(), payload.begin() + static_cast<long>(half));
    Bytes block2 = zlib_compress(payload.data() + half, half);

    Bytes index(48, 0);
    put_le64(index, 0, 0);
    put_le32(index, 8, static_cast<std::uint32_t>(block1.size()));
    put_le32(index, 12, 0);
    put_le32(index, 16, 32);
    put_le32(index, 20, 1);

    put_le64(index, 24, block1.size());
    put_le32(index, 32, static_cast<std::uint32_t>(block2.size()));
    put_le32(index, 36, 32);
    put_le32(index, 40, 32);
    put_le32(index, 44, 5);

    Bytes comp = zlib_compress(index.data(), index.size());

    Bytes uif;
    append(uif, block1);
    append(uif, block2);
    const std::uint64_t blhr_off = uif.size();

    Bytes hdr(16, 0);
    std::memcpy(hdr.data(), "blhr", 4);
    put_le32(hdr, 4, static_cast<std::uint32_t>(8 + comp.size()));
    put_le32(hdr, 12, 2);
    append(uif, hdr);
    append(uif, comp);

    Bytes bbis(64, 0);
    std::memcpy(bbis.data(), "bbis", 4);
    bbis[10] = 8; // image_type
    bbis[11] = 0;
    put_le32(bbis, 16, 64);   // sectors
    put_le32(bbis, 20, 2048); // sector size
    put_le64(bbis, 28, blhr_off);
    append(uif, bbis);

    put_file(dir / "disc.uif", uif);

    minda_error_t err;
    minda_error_clear(&err);
    REQUIRE(convert(dir / "disc.uif", dir / "out.iso", &err) == MINDA_OK);
    CHECK(get_file(dir / "out.iso") == payload);
    fs::remove_all(dir);
}

TEST_CASE("conversion refuses to overwrite without permission", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(32);
    put_file(dir / "disc.bin", raw2352(payload));
    put_text(dir / "disc.cue",
             "FILE \"disc.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
    put_file(dir / "out.iso", Bytes(16, 0xAB));

    minda_convert_options_t opts = minda_convert_options_default();
    opts.overwrite = 0;
    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_convert_to_iso((dir / "disc.bin").string().c_str(),
                               (dir / "out.iso").string().c_str(), &opts,
                               &err) == MINDA_E_ALREADY_EXISTS);
    fs::remove_all(dir);
}

TEST_CASE("progress callback can cancel a conversion", "[convert]")
{
    const fs::path dir = make_workdir();
    const Bytes payload = make_payload(64);
    put_file(dir / "disc.bin", raw2352(payload));
    put_text(dir / "disc.cue",
             "FILE \"disc.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");

    int calls = 0;
    auto cancel = [](const minda_progress_t *, void *user) {
        int *n = static_cast<int *>(user);
        ++(*n);
        return 1;
    };
    minda_convert_options_t opts = minda_convert_options_default();
    opts.overwrite = 1;
    opts.progress = cancel;
    opts.progress_user = &calls;

    minda_error_t err;
    minda_error_clear(&err);
    CHECK(minda_convert_to_iso((dir / "disc.bin").string().c_str(),
                               (dir / "out.iso").string().c_str(), &opts,
                               &err) == MINDA_E_CANCELLED);
    CHECK(calls > 0);
    CHECK_FALSE(fs::exists(dir / "out.iso"));
    fs::remove_all(dir);
}
