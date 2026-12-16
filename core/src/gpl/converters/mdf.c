/*
 * mdf.c - Alcohol 120% MDF/MDS -> ISO converter.
 *
 * The .mdf payload is a raw sector stream; the companion .mds descriptor is
 * used for detection only. Sector layout is auto-detected and the ISO volume
 * descriptor anchors the start of the filesystem.
 *
 * Algorithm informed by mdf2iso (GPL-2.0-or-later), see third_party/ATTRIBUTION.md.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <string.h>

static minda_status_t mdf_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "mdf", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t size = 0;
    if (minda_file_size(in, &size) != MINDA_OK || size < 2048) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "mdf", "cannot size '%s'",
                               ctx->src_path);
    }
    uint32_t ss = 0;
    minda_sector_layout_t layout = minda_detect_sector_layout(in, &ss);

    minda_out_t out;
    minda_status_t st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);
    st = minda_stream_iso_from_pvd(in, 0, size, ss, layout, &out, &prog, err);
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t mdf_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_MDF;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "mdf", "cannot open '%s'",
                               ctx->src_path);
    }
    uint32_t ss = 0;
    (void)minda_detect_sector_layout(in, &ss);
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

const minda_format_handler_t minda_handler_mdf = {
    MINDA_FORMAT_MDF,
    "mdf",
    mdf_to_iso,
    mdf_probe,
    NULL, NULL, NULL, NULL
};
