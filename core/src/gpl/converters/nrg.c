/*
 * nrg.c - Nero NRG -> ISO converter.
 *
 * Parses the NRG footer (NER5/NERO), locates the DAO data chunk and streams
 * its data track. Sector layout (2048 / 2352 Mode 1/2) is auto-detected, and
 * the ISO volume descriptor is used to anchor the start of the filesystem
 * (robust against 150-sector pregaps and container headers).
 *
 * Algorithm informed by nrg2iso (GPL-2.0-or-later), see third_party/ATTRIBUTION.md.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <stdlib.h>
#include <string.h>

static int has_sync(const unsigned char *s)
{
    if (s[0] != 0x00u) {
        return 0;
    }
    for (int i = 1; i <= 10; ++i) {
        if (s[i] != 0xFFu) {
            return 0;
        }
    }
    return s[11] == 0x00u;
}

static void detect_at(FILE *in, uint64_t start, uint32_t *ss,
                      minda_sector_layout_t *layout)
{
    unsigned char b[16];
    if (minda_read_at(in, start, b, sizeof b) == MINDA_OK && has_sync(b)) {
        *ss = 2352;
        *layout = (b[15] == 0x02u) ? MINDA_SEC_2352_MODE2
                                   : MINDA_SEC_2352_MODE1;
        return;
    }
    *ss = 2048;
    *layout = MINDA_SEC_2048;
}

/* Determine the byte range of the DAO data track. */
static minda_status_t data_range(FILE *in, uint64_t size, uint64_t *start,
                                 uint64_t *end, minda_error_t *err)
{
    unsigned char head[16];
    if (minda_read_at(in, 0, head, 8) == MINDA_OK) {
        if (memcmp(head, "DAOI", 4) == 0 || memcmp(head, "DAOX", 4) == 0) {
            uint32_t len = minda_be32(head + 4);
            if ((uint64_t)len + 8 <= size && len > 0) {
                *start = 8;
                *end = 8 + (uint64_t)len;
                return MINDA_OK;
            }
        }
    }

    /* Look for a DAO chunk via the footer's chunk table. */
    unsigned char tail[12];
    uint64_t table = 0;
    size_t got = 0;
    if (minda_read_tail(in, sizeof tail, tail, &got) == MINDA_OK &&
        got == sizeof tail) {
        if (memcmp(tail, "NER5", 4) == 0) {
            table = minda_be64(tail + 4);
        } else if (memcmp(tail + 4, "NERO", 4) == 0) {
            table = minda_be32(tail + 8);
        }
    }
    if (table != 0 && table + 8 <= size) {
        uint64_t pos = table;
        for (int guard = 0; guard < 64 && pos + 8 <= size; ++guard) {
            unsigned char ch[8];
            if (minda_read_at(in, pos, ch, sizeof ch) != MINDA_OK) {
                break;
            }
            uint32_t len = minda_be32(ch + 4);
            if (memcmp(ch, "DAOI", 4) == 0 || memcmp(ch, "DAOX", 4) == 0) {
                if (pos + 8 + (uint64_t)len <= size && len > 0) {
                    *start = pos + 8;
                    *end = pos + 8 + (uint64_t)len;
                    return MINDA_OK;
                }
            }
            if (memcmp(ch, "END!", 4) == 0) {
                break;
            }
            pos += 8 + (uint64_t)len;
        }
    }

    /* Fallback: whole file (raw image with a footer). */
    *start = 0;
    *end = size;
    (void)err;
    return MINDA_OK;
}

static minda_status_t nrg_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "nrg", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t size = 0;
    if (minda_file_size(in, &size) != MINDA_OK || size == 0) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "nrg", "cannot size '%s'",
                               ctx->src_path);
    }

    uint64_t start = 0;
    uint64_t end = 0;
    minda_status_t st = data_range(in, size, &start, &end, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }

    uint32_t ss = 0;
    minda_sector_layout_t layout = MINDA_SEC_2048;
    detect_at(in, start, &ss, &layout);

    minda_out_t out;
    st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);
    st = minda_stream_iso_from_pvd(in, start, end, ss, layout, &out, &prog, err);
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t nrg_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_NRG;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "nrg", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t size = 0;
    if (minda_file_size(in, &size) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "nrg", "cannot size '%s'",
                               ctx->src_path);
    }
    uint64_t start = 0;
    uint64_t end = 0;
    (void)data_range(in, size, &start, &end, err);
    uint32_t ss = 0;
    minda_sector_layout_t layout = MINDA_SEC_2048;
    detect_at(in, start, &ss, &layout);
    info->sector_size = ss;
    info->size_bytes = size;
    info->track_count = 1;
    info->sector_count = ss != 0 ? (end - start) / ss : 0;
    (void)fclose(in);
    return MINDA_OK;
}

const minda_format_handler_t minda_handler_nrg = {
    MINDA_FORMAT_NRG,
    "nrg",
    nrg_to_iso,
    nrg_probe,
    NULL, NULL, NULL, NULL
};
