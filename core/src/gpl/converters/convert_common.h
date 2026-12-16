/*
 * convert_common.h - shared helpers for the GPL format converters.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef MINDA_CONVERT_COMMON_H
#define MINDA_CONVERT_COMMON_H

#include "minda_internal.h"

/* Stream [start_byte, end_byte) of a raw sector stream, writing 2048 bytes of
 * user data per sector to `out`. `sector_size` is the on-disk sector size and
 * `layout` selects where the 2048 user bytes live inside each sector. */
minda_status_t minda_stream_range(FILE *in, uint64_t start_byte,
                                  uint64_t end_byte, uint32_t sector_size,
                                  minda_sector_layout_t layout,
                                  minda_out_t *out, minda_progress_ctx_t *prog,
                                  minda_error_t *err);

/* Locate the ISO 9660 PVD inside [range_start, range_end) and compute the byte
 * offset of ISO sector 0 (PVD sector minus 16). Returns MINDA_OK on success. */
minda_status_t minda_find_pvd(FILE *in, uint64_t range_start, uint64_t range_end,
                              uint32_t sector_size,
                              minda_sector_layout_t layout,
                              uint64_t *iso_start, minda_error_t *err);

/* Convenience: find the PVD, then stream from ISO sector 0 to range_end. */
minda_status_t minda_stream_iso_from_pvd(FILE *in, uint64_t range_start,
                                         uint64_t range_end,
                                         uint32_t sector_size,
                                         minda_sector_layout_t layout,
                                         minda_out_t *out,
                                         minda_progress_ctx_t *prog,
                                         minda_error_t *err);

#endif /* MINDA_CONVERT_COMMON_H */
