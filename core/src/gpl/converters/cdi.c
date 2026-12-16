/*
 * cdi.c - DiscJuggler CDI -> ISO converter.
 *
 * CDI images store raw sectors in one of four layouts (2048, 2352 raw,
 * 2368 PQ, 2448 CD+G). We detect the layout, then anchor the filesystem on the
 * ISO volume descriptor so any leading DiscJuggler header or pregap is
 * dropped from the output.
 *
 * Algorithm informed by cdi2iso (GPL-2.0-or-later), see third_party/ATTRIBUTION.md.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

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

static int cdi_signature(const unsigned char *h)
{
    return h[0] == 0x01u && h[1] == 0x00u && h[2] == 0x00u && h[3] == 0x00u &&
           (h[4] == 0x02u || h[4] == 0x03u) && h[5] == 0x00u &&
           h[6] == 0x00u && h[7] == 0x00u;
}

/* Returns the CDI sector stride, the layout describing user-data offset and
 * the byte offset where the sector stream begins (after the 8-byte header). */
static void cdi_layout(FILE *in, uint32_t *ss, minda_sector_layout_t *layout,
                       uint64_t *data_start)
{
    unsigned char b[16];
    unsigned char sig[8];
    *data_start = 0;
    if (minda_read_at(in, 0, sig, sizeof sig) == MINDA_OK &&
        cdi_signature(sig)) {
        *data_start = 8;
    }
    if (minda_read_at(in, *data_start, b, sizeof b) == MINDA_OK &&
        has_sync(b)) {
        *ss = 2352;
        *layout = (b[15] == 0x02u) ? MINDA_SEC_2352_MODE2
                                   : MINDA_SEC_2352_MODE1;
        return;
    }
    if (minda_read_at(in, *data_start + 2352, b, sizeof b) == MINDA_OK &&
        has_sync(b)) {
        *ss = 2368; /* PQ: 16-byte header + 2048 data + 304 ECC */
        *layout = (b[15] == 0x02u) ? MINDA_SEC_2352_MODE2
                                   : MINDA_SEC_2352_MODE1;
        return;
    }
    if (minda_read_at(in, *data_start + 2448, b, sizeof b) == MINDA_OK &&
        has_sync(b)) {
        *ss = 2448; /* CD+G */
        *layout = MINDA_SEC_2352_MODE1;
        return;
    }
    *ss = 2048;
    *layout = MINDA_SEC_2048;
}

static minda_status_t cdi_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "cdi", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t size = 0;
    if (minda_file_size(in, &size) != MINDA_OK || size < 2048) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "cdi", "cannot size '%s'",
                               ctx->src_path);
    }
    uint32_t ss = 0;
    minda_sector_layout_t layout = MINDA_SEC_2048;
    uint64_t data_start = 0;
    cdi_layout(in, &ss, &layout, &data_start);

    minda_out_t out;
    minda_status_t st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);
    st = minda_stream_iso_from_pvd(in, data_start, size, ss, layout, &out,
                                   &prog, err);
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t cdi_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_CDI;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "cdi", "cannot open '%s'",
                               ctx->src_path);
    }
    uint32_t ss = 0;
    minda_sector_layout_t layout = MINDA_SEC_2048;
    uint64_t data_start = 0;
    cdi_layout(in, &ss, &layout, &data_start);
    uint64_t size = 0;
    if (minda_file_size(in, &size) == MINDA_OK) {
        info->size_bytes = size;
        info->sector_count = ss != 0 ? size / ss : 0;
    }
    info->sector_size = ss;
    info->track_count = 1;
    (void)fclose(in);
    return MINDA_OK;
}

const minda_format_handler_t minda_handler_cdi = {
    MINDA_FORMAT_CDI,
    "cdi",
    cdi_to_iso,
    cdi_probe,
    NULL, NULL, NULL, NULL
};
