/*
 * uif.c - MagicISO UIF -> ISO converter.
 *
 * A UIF ends with a 64-byte "bbis" descriptor pointing at a "blhr" block
 * index. The index is zlib-compressed; each block is stored raw (type 1),
 * zero-filled (type 3) or zlib-compressed (type 5) and placed at a sector
 * offset. We reconstruct the ISO by writing each block at its offset.
 *
 * Clean reimplementation of the uif2iso algorithm (GPL-2.0-or-later, Luigi
 * Auriemma). DES-encrypted UIFs are rejected with UNSUPPORTED_FEATURE.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define UIF_BBIS_SIZE 64u
#define UIF_BLHR_HDR  16u
#define UIF_BLK_ENTRY 24u

typedef struct {
    uint64_t blhr;
    uint32_t sectors;
    uint32_t sectorsz;
    uint16_t image_type;
    uint32_t blhr_size;
    uint32_t blhr_num;
} uif_info_t;

static int inflate_zlib(const unsigned char *in, size_t insz,
                        unsigned char *out, size_t outsz, size_t *outlen)
{
    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit(&z) != Z_OK) {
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

static minda_status_t read_bbis(FILE *in, uint64_t file_size, uif_info_t *u,
                                minda_error_t *err)
{
    if (file_size < UIF_BBIS_SIZE) {
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "file too small for a UIF trailer");
    }
    unsigned char b[UIF_BBIS_SIZE];
    if (minda_read_at(in, file_size - UIF_BBIS_SIZE, b, sizeof b) != MINDA_OK) {
        return minda_set_error(err, MINDA_E_IO, "uif", "cannot read trailer");
    }
    if (memcmp(b, "bbis", 4) != 0) {
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT, "uif",
                               "missing bbis signature");
    }
    u->image_type = (uint16_t)(b[10] | (b[11] << 8));
    u->sectors = minda_le32(b + 16);
    u->sectorsz = minda_le32(b + 20);
    u->blhr = minda_le64(b + 28);
    if (u->sectorsz == 0 || u->sectorsz > 4096 || u->sectors == 0) {
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "invalid sector geometry");
    }
    return MINDA_OK;
}

static minda_status_t read_blhr(FILE *in, uint64_t file_size, uif_info_t *u,
                                minda_error_t *err)
{
    if (u->blhr + UIF_BLHR_HDR > file_size) {
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "block index outside file");
    }
    unsigned char hdr[UIF_BLHR_HDR];
    if (minda_read_at(in, u->blhr, hdr, sizeof hdr) != MINDA_OK) {
        return minda_set_error(err, MINDA_E_IO, "uif",
                               "cannot read block index header");
    }
    if (memcmp(hdr, "blhr", 4) != 0) {
        if (memcmp(hdr, "bsdr", 4) == 0) {
            return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "uif",
                                   "DES-encrypted UIF is not supported");
        }
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "bad blhr signature");
    }
    u->blhr_size = minda_le32(hdr + 4);
    u->blhr_num = minda_le32(hdr + 12);
    if (u->blhr_size < 8 || u->blhr_num == 0 ||
        u->blhr_num > (1u << 22)) {
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "invalid block index");
    }
    return MINDA_OK;
}

static minda_status_t uif_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "uif", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t file_size = 0;
    if (minda_file_size(in, &file_size) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "uif", "cannot size '%s'",
                               ctx->src_path);
    }
    uif_info_t u;
    memset(&u, 0, sizeof u);
    minda_status_t st = read_bbis(in, file_size, &u, err);
    if (st == MINDA_OK) {
        st = read_blhr(in, file_size, &u, err);
    }
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    if (u.image_type != 8 && u.sectorsz != 2048) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "uif",
                               "image type %u with %u-byte sectors is not "
                               "an ISO image", u.image_type, u.sectorsz);
    }

    uint64_t idx_comp = (uint64_t)u.blhr_size - 8u;
    uint64_t idx_raw = (uint64_t)u.blhr_num * UIF_BLK_ENTRY;
    if (idx_comp > (1u << 28) || idx_raw > (1u << 28)) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_LIMIT, "uif",
                               "block index too large");
    }
    unsigned char *comp = (unsigned char *)malloc((size_t)idx_comp);
    unsigned char *idx = (unsigned char *)malloc((size_t)idx_raw);
    if (comp == NULL || idx == NULL) {
        free(comp);
        free(idx);
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_NOMEM, "uif", "out of memory");
    }
    if (minda_read_at(in, u.blhr + UIF_BLHR_HDR, comp, (size_t)idx_comp) !=
        MINDA_OK) {
        free(comp);
        free(idx);
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "uif",
                               "cannot read block index");
    }
    size_t idx_got = 0;
    if (!inflate_zlib(comp, (size_t)idx_comp, idx, (size_t)idx_raw, &idx_got) ||
        idx_got < (size_t)idx_raw) {
        free(comp);
        free(idx);
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_CORRUPT, "uif",
                               "cannot inflate block index");
    }
    free(comp);

    minda_out_t out;
    st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        free(idx);
        (void)fclose(in);
        return st;
    }

    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);

    uint64_t iso_size = (uint64_t)u.sectors * u.sectorsz;
    unsigned char *blk_in = NULL;
    unsigned char *blk_out = NULL;
    size_t blk_in_cap = 0;
    size_t blk_out_cap = 0;

    for (uint32_t i = 0; i < u.blhr_num; ++i) {
        const unsigned char *e = idx + (size_t)i * UIF_BLK_ENTRY;
        uint64_t offset = minda_le64(e);
        uint32_t zsize = minda_le32(e + 8);
        uint32_t sector = minda_le32(e + 12);
        uint32_t nsect = minda_le32(e + 16);
        uint32_t type = minda_le32(e + 20);
        uint64_t out_size = (uint64_t)nsect * u.sectorsz;
        uint64_t out_at = (uint64_t)sector * u.sectorsz;
        if (out_at + out_size > iso_size || out_size > (1u << 28)) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "uif",
                                 "block %u exceeds image bounds", i);
            break;
        }
        if (zsize > 0) {
            if (offset + zsize > file_size) {
                st = minda_set_error(err, MINDA_E_CORRUPT, "uif",
                                     "block %u outside file", i);
                break;
            }
            if (zsize > blk_in_cap) {
                unsigned char *p = (unsigned char *)realloc(blk_in, zsize);
                if (p == NULL) {
                    st = minda_set_error(err, MINDA_E_NOMEM, "uif",
                                         "out of memory");
                    break;
                }
                blk_in = p;
                blk_in_cap = zsize;
            }
            if (minda_read_at(in, offset, blk_in, zsize) != MINDA_OK) {
                st = minda_set_error(err, MINDA_E_IO, "uif",
                                     "cannot read block %u", i);
                break;
            }
        }
        if ((size_t)out_size > blk_out_cap) {
            unsigned char *p = (unsigned char *)realloc(blk_out,
                                                        (size_t)out_size);
            if (p == NULL) {
                st = minda_set_error(err, MINDA_E_NOMEM, "uif",
                                     "out of memory");
                break;
            }
            blk_out = p;
            blk_out_cap = (size_t)out_size;
        }

        if (type == 1) {
            if (zsize > out_size) {
                st = minda_set_error(err, MINDA_E_CORRUPT, "uif",
                                     "block %u larger than its slot", i);
                break;
            }
            if (zsize > 0) {
                memcpy(blk_out, blk_in, zsize);
            }
            memset(blk_out + zsize, 0, (size_t)out_size - zsize);
        } else if (type == 3) {
            memset(blk_out, 0, (size_t)out_size);
        } else if (type == 5) {
            size_t got = 0;
            if (!inflate_zlib(blk_in, zsize, blk_out, (size_t)out_size, &got)) {
                st = minda_set_error(err, MINDA_E_CORRUPT, "uif",
                                     "zlib error in block %u", i);
                break;
            }
            if (got < out_size) {
                memset(blk_out + got, 0, (size_t)out_size - got);
            }
        } else {
            st = minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "uif",
                                 "unknown block type %u", type);
            break;
        }

        st = minda_out_write_at(&out, out_at, blk_out, (size_t)out_size, err);
        if (st != MINDA_OK) {
            break;
        }
        if (minda_progress_report(&prog, i + 1, u.blhr_num, NULL)) {
            st = minda_set_error(err, MINDA_E_CANCELLED, "uif",
                                 "cancelled by progress callback");
            break;
        }
    }

    if (st == MINDA_OK) {
        st = minda_out_truncate(&out, iso_size, err);
    }
    free(blk_in);
    free(blk_out);
    free(idx);
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t uif_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_UIF;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "uif", "cannot open '%s'",
                               ctx->src_path);
    }
    uint64_t size = 0;
    uif_info_t u;
    memset(&u, 0, sizeof u);
    minda_status_t st = MINDA_E_IO;
    if (minda_file_size(in, &size) == MINDA_OK) {
        st = read_bbis(in, size, &u, err);
    }
    if (st == MINDA_OK) {
        info->size_bytes = size;
        info->sector_size = u.sectorsz;
        info->sector_count = u.sectors;
        info->track_count = 1;
    }
    (void)fclose(in);
    return st;
}

const minda_format_handler_t minda_handler_uif = {
    MINDA_FORMAT_UIF,
    "uif",
    uif_to_iso,
    uif_probe,
    NULL, NULL, NULL, NULL
};
