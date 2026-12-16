/*
 * iso_probe.c - minimal ISO 9660 Primary Volume Descriptor probe. Extracts
 * volume label, system/application ids, size and El Torito boot flag without
 * libarchive, so metadata is available even in LGPL-only builds.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <string.h>

#define PVD_SECTOR 16u
#define SECTOR     2048u
#define PVD_OFFSET (PVD_SECTOR * SECTOR)

static void copy_field(char *dst, size_t dst_size, const unsigned char *src,
                       size_t src_len)
{
    if (dst_size == 0) {
        return;
    }
    size_t n = src_len < dst_size - 1 ? src_len : dst_size - 1;
    memcpy(dst, src, n);
    while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\0')) {
        --n;
    }
    dst[n] = '\0';
}

minda_status_t minda_iso_probe(const char *path, minda_image_info_t *info,
                               minda_error_t *err)
{
    if (path == NULL || info == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "iso-probe",
                               "path and info must be non-NULL");
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "iso-probe",
                               "cannot open '%s'", path);
    }

    unsigned char pvd[SECTOR];
    if (minda_read_at(fp, PVD_OFFSET, pvd, sizeof pvd) != MINDA_OK) {
        (void)fclose(fp);
        return minda_set_error(err, MINDA_E_CORRUPT, "iso-probe",
                               "'%s' is too small to contain an ISO 9660 PVD",
                               path);
    }
    if (pvd[0] != 0x01u || memcmp(pvd + 1, "CD001", 5) != 0) {
        (void)fclose(fp);
        return minda_set_error(err, MINDA_E_CORRUPT, "iso-probe",
                               "no ISO 9660 primary volume descriptor in '%s'",
                               path);
    }

    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_ISO;
    info->sector_size = SECTOR;
    info->sector_count = minda_le32(pvd + 80); /* volume space size */
    info->track_count = 1;
    copy_field(info->system_id, sizeof info->system_id, pvd + 8, 32);
    copy_field(info->volume_label, sizeof info->volume_label, pvd + 40, 32);
    copy_field(info->application_id, sizeof info->application_id, pvd + 574,
               128);

    /* Walk the volume descriptor set looking for an El Torito boot record. */
    unsigned char vd[SECTOR];
    uint64_t off = PVD_OFFSET;
    for (unsigned i = 0; i < 32; ++i) {
        if (minda_read_at(fp, off, vd, sizeof vd) != MINDA_OK) {
            break;
        }
        if (memcmp(vd + 1, "CD001", 5) != 0) {
            break;
        }
        if (vd[0] == 0x00u && memcmp(vd + 7, "EL TORITO SPECIFICATION", 23) == 0) {
            info->is_bootable = 1;
        }
        if (vd[0] == 0xFFu) {
            break;
        }
        off += SECTOR;
    }

    uint64_t size = 0;
    if (minda_file_size(fp, &size) == MINDA_OK) {
        info->size_bytes = size;
    }
    (void)fclose(fp);
    return MINDA_OK;
}
