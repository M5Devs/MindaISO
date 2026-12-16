/*
 * daa.c - PowerISO DAA / GBI -> ISO converter.
 *
 * Clean reimplementation of the daa2iso decode algorithm (GPL-2.0-or-later,
 * Luigi Auriemma) using system zlib for deflate and liblzma for LZMA1. No
 * globals, no exit(), no stdout. Supports DAA v1.00 and v1.10, including the
 * "lame" index transforms and the optional x86 LZMA prefilter.
 *
 * Password-protected archives and unknown compression types return
 * MINDA_E_UNSUPPORTED_FEATURE rather than guessing.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <lzma.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define DAA_HEADER_SIZE 76u
#define DAA_LZMA_PROPS  5u

typedef struct {
    uint32_t size_offset;
    uint32_t version;
    uint32_t data_offset;
    uint32_t b1;
    uint32_t b0;
    uint32_t chunksize;
    uint64_t isosize;
    uint64_t daasize;
    unsigned char hdata[16];
    uint32_t crc;
    int is_gbi;
} daa_header_t;

static void parse_header(const unsigned char *raw, daa_header_t *h)
{
    h->size_offset = minda_le32(raw + 16);
    h->version = minda_le32(raw + 20);
    h->data_offset = minda_le32(raw + 24);
    h->b1 = minda_le32(raw + 28);
    h->b0 = minda_le32(raw + 32);
    h->chunksize = minda_le32(raw + 36);
    h->isosize = minda_le64(raw + 40);
    h->daasize = minda_le64(raw + 48);
    memcpy(h->hdata, raw + 56, sizeof h->hdata);
    h->crc = minda_le32(raw + 72);
    h->is_gbi = (memcmp(raw, "GBI", 3) == 0);
}

/* Raw DEFLATE (no zlib header), as produced by daa2iso's tinf reader. */
static int inflate_raw(const unsigned char *in, size_t insz, unsigned char *out,
                       size_t outsz, size_t *outlen)
{
    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit2(&z, -15) != Z_OK) {
        return 0;
    }
    z.next_in = (Bytef *)(uintptr_t)in;
    z.avail_in = (uInt)insz;
    z.next_out = (Bytef *)out;
    z.avail_out = (uInt)outsz;
    int r = inflate(&z, Z_FINISH);
    *outlen = (size_t)z.total_out;
    inflateEnd(&z);
    return (r == Z_STREAM_END) || (r == Z_OK && z.avail_out == 0);
}

static int lzma_decode(const unsigned char *props, size_t props_size, int x86,
                       const unsigned char *in, size_t insz, unsigned char *out,
                       size_t outsz, size_t *outlen)
{
    lzma_filter filters[3];
    memset(filters, 0, sizeof filters);
    lzma_filter lz;
    lz.id = LZMA_FILTER_LZMA1;
    lz.options = NULL;
    if (lzma_properties_decode(&lz, NULL, props, props_size) != LZMA_OK) {
        return 0;
    }
    size_t n = 0;
    if (x86) {
        filters[n].id = LZMA_FILTER_X86;
        filters[n].options = NULL;
        ++n;
    }
    filters[n] = lz;
    ++n;
    filters[n].id = LZMA_VLI_UNKNOWN;
    filters[n].options = NULL;

    size_t in_pos = 0;
    size_t out_pos = 0;
    lzma_ret r = lzma_raw_buffer_decode(filters, NULL, in, &in_pos, insz, out,
                                        &out_pos, outsz);
    free(lz.options);
    *outlen = out_pos;
    return r == LZMA_OK;
}

static void poweriso_lame(unsigned char *data, size_t size, uint64_t isosize)
{
    uint64_t sectors = isosize / 0x800u;
    unsigned char a = (unsigned char)((sectors >> 8) & 0xffu);
    unsigned char c = (unsigned char)(sectors & 0xffu);
    for (size_t i = 0; i < size; ++i) {
        data[i] = (unsigned char)(data[i] - c);
        c = (unsigned char)(c + a);
    }
}

static void gburner_lame(unsigned char *data, size_t size, unsigned char crc8)
{
    unsigned char d = (unsigned char)(size >> 2);
    for (size_t i = 0; i < size; ++i) {
        data[i] = (unsigned char)(data[i] - crc8);
        data[i] = (unsigned char)(data[i] ^ d);
    }
}

static uint32_t read_bits(unsigned bits, const unsigned char *in,
                          unsigned in_bits, int lame, int lame_increase,
                          unsigned *lame_n)
{
    static const unsigned char powerisux[8] = {0x0A, 0x35, 0x2D, 0x3F,
                                               0x08, 0x33, 0x09, 0x15};
    if (bits > 32u) {
        return 0;
    }
    uint32_t mask = (bits == 32u) ? 0xffffffffu : ((1u << bits) - 1u);
    unsigned seek_bits;
    unsigned rem;
    unsigned seek = 0;
    uint32_t ret = 0;
    for (;;) {
        seek_bits = in_bits & 7u;
        ret |= ((uint32_t)(in[in_bits >> 3] >> seek_bits)) << seek;
        rem = 8u - seek_bits;
        if (rem >= bits) {
            break;
        }
        bits -= rem;
        in_bits += rem;
        seek += rem;
    }
    if (lame) {
        uint32_t k = (uint32_t)(*lame_n ^ powerisux[*lame_n & 7u]) & 0xffu;
        ret ^= k * 0x01010101u;
        if (lame_increase) {
            ++(*lame_n);
        }
    }
    return ret & mask;
}

static minda_status_t validate_header(const daa_header_t *h, uint64_t file_size,
                                      minda_error_t *err)
{
    if (h->isosize == 0 || h->isosize > (1ull << 40)) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                               "implausible ISO size in header");
    }
    uint32_t doff = (h->version == 0x110u)
                        ? (h->data_offset & 0xffffffu)
                        : h->data_offset;
    if (h->size_offset < DAA_HEADER_SIZE || h->size_offset > file_size ||
        doff < h->size_offset || doff > file_size) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                               "invalid index/data offsets in header");
    }
    if (h->version != 0x100u && h->version != 0x110u) {
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "daa",
                               "unsupported DAA version 0x%x", h->version);
    }
    return MINDA_OK;
}

/* Walk the record area between the header and the index table, rejecting
 * password-protected archives. */
static minda_status_t scan_records(FILE *in, const daa_header_t *h,
                                   minda_error_t *err)
{
    uint64_t pos = DAA_HEADER_SIZE;
    while (pos < h->size_offset) {
        unsigned char rec[8];
        if (minda_read_at(in, pos, rec, sizeof rec) != MINDA_OK) {
            break;
        }
        uint32_t type = minda_le32(rec);
        uint32_t len = minda_le32(rec + 4);
        if (len < 8) {
            return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                   "malformed record length");
        }
        if (type == 3u) {
            return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "daa",
                                   "password-protected DAA is not supported");
        }
        pos += len;
    }
    return MINDA_OK;
}

static minda_status_t write_chunk(minda_out_t *out, const unsigned char *buf,
                                  size_t len, uint64_t *written,
                                  uint64_t isosize, minda_error_t *err)
{
    if (*written >= isosize) {
        return MINDA_OK;
    }
    uint64_t remain = isosize - *written;
    size_t take = (len > remain) ? (size_t)remain : len;
    minda_status_t st = minda_out_write(out, buf, take, err);
    if (st == MINDA_OK) {
        *written += take;
    }
    return st;
}

static minda_status_t daa_v100(FILE *in, const daa_header_t *h,
                               minda_out_t *out, minda_progress_ctx_t *prog,
                               minda_error_t *err)
{
    uint32_t idx_bytes = h->data_offset - h->size_offset;
    uint32_t count = idx_bytes / 3u;
    if (count == 0) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa", "empty index");
    }
    unsigned char *idx = (unsigned char *)calloc(1, (size_t)idx_bytes + 4u);
    if (idx == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "daa", "out of memory");
    }
    minda_status_t st = minda_read_at(in, h->size_offset, idx, idx_bytes);
    if (st != MINDA_OK) {
        free(idx);
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot read index");
    }

    uint32_t max_clen = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t clen = ((uint32_t)idx[i * 3u] << 16) |
                        (uint32_t)idx[i * 3u + 1] |
                        ((uint32_t)idx[i * 3u + 2] << 8);
        if (clen > max_clen) {
            max_clen = clen;
        }
    }
    free(idx);

    size_t in_cap = (size_t)max_clen + 64u;
    if (in_cap < (size_t)h->chunksize + 64u) {
        in_cap = (size_t)h->chunksize + 64u;
    }
    unsigned char *inbuf = (unsigned char *)malloc(in_cap);
    unsigned char *outbuf = (unsigned char *)malloc(h->chunksize);
    idx = (unsigned char *)calloc(1, (size_t)idx_bytes + 4u);
    if (inbuf == NULL || outbuf == NULL || idx == NULL) {
        free(inbuf);
        free(outbuf);
        free(idx);
        return minda_set_error(err, MINDA_E_NOMEM, "daa", "out of memory");
    }
    if (minda_read_at(in, h->size_offset, idx, idx_bytes) != MINDA_OK) {
        free(inbuf);
        free(outbuf);
        free(idx);
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot read index");
    }

    uint64_t pos = h->data_offset;
    uint64_t written = 0;
    st = MINDA_OK;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t clen = ((uint32_t)idx[i * 3u] << 16) |
                        (uint32_t)idx[i * 3u + 1] |
                        ((uint32_t)idx[i * 3u + 2] << 8);
        if (clen == 0 || clen > in_cap) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                 "invalid chunk length %u", clen);
            break;
        }
        if (minda_read_at(in, pos, inbuf, clen) != MINDA_OK) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                 "truncated chunk %u", i);
            break;
        }
        pos += clen;
        size_t outlen = 0;
        if (!inflate_raw(inbuf, clen, outbuf, h->chunksize, &outlen)) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                 "deflate error in chunk %u", i);
            break;
        }
        st = write_chunk(out, outbuf, outlen, &written, h->isosize, err);
        if (st != MINDA_OK) {
            break;
        }
        if (minda_progress_report(prog, i + 1, count, NULL)) {
            st = minda_set_error(err, MINDA_E_CANCELLED, "daa",
                                 "cancelled by progress callback");
            break;
        }
    }

    free(inbuf);
    free(outbuf);
    free(idx);
    return st;
}

static minda_status_t daa_v110(FILE *in, const daa_header_t *h,
                               minda_out_t *out, minda_progress_ctx_t *prog,
                               minda_error_t *err)
{
    uint32_t ver_y = h->chunksize;
    uint32_t data_offset = h->data_offset & 0xffffffu;
    uint32_t chunksize = (h->chunksize & 0xfffu) << 14;
    if (chunksize == 0) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa", "zero chunk size");
    }
    unsigned bittype = h->hdata[5] & 7u;
    unsigned bitsize = h->hdata[5] >> 3;
    if (bitsize != 0) {
        bitsize += 10;
    } else {
        bitsize = 0;
        for (uint32_t len = chunksize; len > bittype; len >>= 1) {
            ++bitsize;
        }
    }
    if (bitsize == 0 || bitsize > 32 || bittype > 32) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                               "invalid bit widths");
    }

    uint64_t idx_bytes64 = (uint64_t)data_offset - h->size_offset;
    if (idx_bytes64 == 0 || idx_bytes64 > (1u << 26)) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                               "invalid index size");
    }
    uint32_t idx_bytes = (uint32_t)idx_bytes64;
    uint32_t count = (uint32_t)(((uint64_t)idx_bytes << 3) /
                                (uint64_t)(bitsize + bittype));
    if (count == 0) {
        return minda_set_error(err, MINDA_E_CORRUPT, "daa", "empty index");
    }

    int dolamebits = (ver_y & 0x20000u) != 0;
    int dolame = (ver_y & 0x8000000u) != 0;
    uint32_t dataz = 0;
    if ((ver_y & 0x4000u) != 0) {
        dataz = minda_le32(h->hdata + 1);
    }
    int x86 = (h->hdata[6] != 0);

    unsigned char *idx = (unsigned char *)calloc(1, (size_t)idx_bytes + 4u);
    if (idx == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "daa", "out of memory");
    }
    minda_status_t st = MINDA_OK;
    if (dataz != 0) {
        if (dataz > (1u << 26)) {
            free(idx);
            return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                   "invalid compressed index size");
        }
        unsigned char *z = (unsigned char *)malloc(dataz);
        if (z == NULL) {
            free(idx);
            return minda_set_error(err, MINDA_E_NOMEM, "daa", "out of memory");
        }
        if (minda_read_at(in, h->size_offset, z, dataz) != MINDA_OK) {
            free(z);
            free(idx);
            return minda_set_error(err, MINDA_E_IO, "daa",
                                   "cannot read compressed index");
        }
        size_t outlen = 0;
        if (!inflate_raw(z, dataz, idx, idx_bytes, &outlen) ||
            outlen < idx_bytes) {
            free(z);
            free(idx);
            return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                   "cannot inflate index table");
        }
        free(z);
    } else if (minda_read_at(in, h->size_offset, idx, idx_bytes) != MINDA_OK) {
        free(idx);
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot read index");
    }

    if (h->is_gbi) {
        gburner_lame(idx, idx_bytes, (unsigned char)(h->crc & 0xffu));
    }
    if (dolame) {
        poweriso_lame(idx, idx_bytes, h->isosize);
    }

    size_t in_cap = (size_t)chunksize * 2u + 64u;
    unsigned char *inbuf = (unsigned char *)malloc(in_cap);
    unsigned char *outbuf = (unsigned char *)malloc(chunksize);
    if (inbuf == NULL || outbuf == NULL) {
        free(inbuf);
        free(outbuf);
        free(idx);
        return minda_set_error(err, MINDA_E_NOMEM, "daa", "out of memory");
    }

    uint64_t pos = data_offset;
    uint64_t written = 0;
    unsigned lame_n = 0;
    unsigned bitpos = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t len = read_bits(bitsize, idx, bitpos, dolamebits, 0, &lame_n);
        bitpos += bitsize;
        len += DAA_LZMA_PROPS;
        int ztype = (int)read_bits(bittype, idx, bitpos, dolamebits, 1,
                                   &lame_n);
        bitpos += bittype;
        if (len >= chunksize) {
            ztype = -1;
        }
        if (len == 0 || len > in_cap) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                 "invalid chunk length %u", len);
            break;
        }
        if (minda_read_at(in, pos, inbuf, len) != MINDA_OK) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                 "truncated chunk %u", i);
            break;
        }
        pos += len;

        size_t outlen = 0;
        if (ztype == -1) {
            outlen = (len >= chunksize) ? chunksize : len;
            memcpy(outbuf, inbuf, outlen);
        } else if (ztype == 0) {
            if (!lzma_decode(h->hdata + 7, DAA_LZMA_PROPS, x86, inbuf, len,
                             outbuf, chunksize, &outlen)) {
                st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                     "LZMA error in chunk %u", i);
                break;
            }
        } else if (ztype == 1) {
            if (!inflate_raw(inbuf, len, outbuf, chunksize, &outlen)) {
                st = minda_set_error(err, MINDA_E_CORRUPT, "daa",
                                     "deflate error in chunk %u", i);
                break;
            }
        } else {
            st = minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "daa",
                                 "unknown compression type %d", ztype);
            break;
        }

        st = write_chunk(out, outbuf, outlen, &written, h->isosize, err);
        if (st != MINDA_OK) {
            break;
        }
        if (minda_progress_report(prog, i + 1, count, NULL)) {
            st = minda_set_error(err, MINDA_E_CANCELLED, "daa",
                                 "cancelled by progress callback");
            break;
        }
    }

    free(inbuf);
    free(outbuf);
    free(idx);
    return st;
}

static minda_status_t daa_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t file_size = 0;
    if (minda_file_size(in, &file_size) != MINDA_OK ||
        file_size < DAA_HEADER_SIZE) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_CORRUPT, "daa",
                               "file too small to be a DAA image");
    }
    unsigned char raw[DAA_HEADER_SIZE];
    if (minda_read_at(in, 0, raw, sizeof raw) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot read header");
    }
    if (memcmp(raw, "DAA", 3) != 0 && memcmp(raw, "GBI", 3) != 0 &&
        memcmp(raw, "\xb8\xbd\xb6", 3) != 0) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT, "daa",
                               "bad DAA/GBI signature");
    }
    daa_header_t h;
    parse_header(raw, &h);
    minda_status_t st = validate_header(&h, file_size, err);
    if (st == MINDA_OK) {
        st = scan_records(in, &h, err);
    }
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }

    minda_out_t out;
    st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);
    if (h.version == 0x100u) {
        st = daa_v100(in, &h, &out, &prog, err);
    } else {
        st = daa_v110(in, &h, &out, &prog, err);
    }
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t daa_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_DAA;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "daa", "cannot open '%s'",
                               ctx->src_path);
    }
    unsigned char raw[DAA_HEADER_SIZE];
    if (minda_read_at(in, 0, raw, sizeof raw) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_CORRUPT, "daa", "short header");
    }
    daa_header_t h;
    parse_header(raw, &h);
    uint64_t size = 0;
    if (minda_file_size(in, &size) == MINDA_OK) {
        info->size_bytes = size;
    }
    info->sector_size = 2048;
    info->sector_count = h.isosize / 2048u;
    info->track_count = 1;
    (void)fclose(in);
    return MINDA_OK;
}

const minda_format_handler_t minda_handler_daa = {
    MINDA_FORMAT_DAA,
    "daa",
    daa_to_iso,
    daa_probe,
    NULL, NULL, NULL, NULL
};
