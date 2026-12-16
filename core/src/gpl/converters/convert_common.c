/*
 * convert_common.c - shared raw-sector streaming for the GPL converters.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <stdlib.h>
#include <string.h>

#define MAX_PVD_SCAN_SECTORS 512u

minda_status_t minda_stream_range(FILE *in, uint64_t start_byte,
                                  uint64_t end_byte, uint32_t sector_size,
                                  minda_sector_layout_t layout,
                                  minda_out_t *out, minda_progress_ctx_t *prog,
                                  minda_error_t *err)
{
    if (in == NULL || out == NULL || sector_size == 0) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "convert",
                               "invalid stream parameters");
    }
    if (end_byte > start_byte && sector_size < 2048u) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "convert",
                               "sector size %u too small", sector_size);
    }

    unsigned char *sector = (unsigned char *)malloc(sector_size);
    if (sector == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "convert", "out of memory");
    }
    unsigned char user[2048];
    if (minda_read_at(in, start_byte, user, 0) != MINDA_OK) {
        free(sector);
        return minda_set_error(err, MINDA_E_IO, "convert", "seek failed");
    }

    uint64_t total = (end_byte > start_byte)
                         ? (end_byte - start_byte) / sector_size
                         : 0;
    uint64_t done = 0;
    minda_status_t st = MINDA_OK;

    for (uint64_t off = start_byte; off + sector_size <= end_byte;
         off += sector_size) {
        if (fread(sector, 1, sector_size, in) != sector_size) {
            st = minda_set_error(err, MINDA_E_CORRUPT, "convert",
                                 "unexpected end of input at offset %llu",
                                 (unsigned long long)off);
            break;
        }
        if (!minda_sector_to_2048(sector, layout, user)) {
            continue;
        }
        st = minda_out_write(out, user, sizeof user, err);
        if (st != MINDA_OK) {
            break;
        }
        ++done;
        if (minda_progress_report(prog, done, total, NULL)) {
            st = minda_set_error(err, MINDA_E_CANCELLED, "convert",
                                 "cancelled by progress callback");
            break;
        }
    }
    free(sector);
    return st;
}

minda_status_t minda_find_pvd(FILE *in, uint64_t range_start, uint64_t range_end,
                              uint32_t sector_size,
                              minda_sector_layout_t layout,
                              uint64_t *iso_start, minda_error_t *err)
{
    if (in == NULL || iso_start == NULL || sector_size == 0) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "convert",
                               "invalid PVD scan parameters");
    }
    unsigned char *sector = (unsigned char *)malloc(sector_size);
    if (sector == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "convert", "out of memory");
    }
    unsigned char user[2048];
    uint64_t limit = range_start + (uint64_t)MAX_PVD_SCAN_SECTORS * sector_size;
    if (limit > range_end) {
        limit = range_end;
    }

    minda_status_t st = minda_set_error(err, MINDA_E_CORRUPT, "convert",
                                        "no ISO 9660 volume descriptor found");
    for (uint64_t off = range_start; off + sector_size <= limit;
         off += sector_size) {
        if (minda_read_at(in, off, sector, sector_size) != MINDA_OK) {
            break;
        }
        if (!minda_sector_to_2048(sector, layout, user)) {
            continue;
        }
        if (user[0] == 0x01u && memcmp(user + 1, "CD001", 5) == 0) {
            uint64_t pvd_iso_sector = 16u;
            uint64_t base = off - pvd_iso_sector * sector_size;
            if (off >= pvd_iso_sector * sector_size && base >= range_start) {
                *iso_start = base;
                if (err != NULL) {
                    minda_error_clear(err);
                }
                st = MINDA_OK;
            }
            break;
        }
    }
    free(sector);
    return st;
}

minda_status_t minda_stream_iso_from_pvd(FILE *in, uint64_t range_start,
                                         uint64_t range_end,
                                         uint32_t sector_size,
                                         minda_sector_layout_t layout,
                                         minda_out_t *out,
                                         minda_progress_ctx_t *prog,
                                         minda_error_t *err)
{
    uint64_t iso_start = 0;
    minda_status_t st = minda_find_pvd(in, range_start, range_end, sector_size,
                                       layout, &iso_start, err);
    if (st != MINDA_OK) {
        return st;
    }
    return minda_stream_range(in, iso_start, range_end, sector_size, layout, out,
                              prog, err);
}
