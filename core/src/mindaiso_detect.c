/*
 * mindaiso_detect.c - format auto-detection from magic bytes.
 *
 * Magic signatures were taken from the reference implementations studied in
 * third_party/ (see third_party/ATTRIBUTION.md):
 *
 *   ISO9660 : Primary Volume Descriptor at sector 16 (offset 0x8000):
 *             type=0x01, identifier "CD001".            (nrg2iso/mdf2iso)
 *   DAA     : 16-byte signature field begins "DAA" or "GBI".  (daa2iso)
 *   UIF     : 64-byte "bbis" trailer at end of file.          (uif2iso)
 *   NRG     : trailer "NER5" (v2) or "NERO" (v1) at end.      (nrg2iso)
 *   CDI     : DiscJuggler header 01 00 00 00 {02|03} 00 00 00.(cdi2iso)
 *   MDF     : companion ".mds" begins with "MEDIA DESCRIPTOR".
 *   BIN/CUE : companion ".cue" sheet, or raw 2352-byte sector sync.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <stdlib.h>
#include <string.h>

#define ISO_PVD_OFFSET (16u * 2048u)
#define ISO_PVD_LEN    8u
#define UIF_TRAILER    64u
#define NRG2_TRAILER   12u
#define NRG1_TRAILER   8u

static int looks_like_iso(FILE *fp)
{
    unsigned char pvd[ISO_PVD_LEN];
    if (minda_read_at(fp, ISO_PVD_OFFSET, pvd, sizeof pvd) != MINDA_OK) {
        return 0;
    }
    /* PVD: volume descriptor type 1, standard identifier "CD001". */
    return pvd[0] == 0x01u && memcmp(pvd + 1, "CD001", 5) == 0;
}

static int looks_like_daa(FILE *fp, uint64_t size)
{
    unsigned char head[16];
    if (size < sizeof head || minda_read_at(fp, 0, head, sizeof head) != MINDA_OK) {
        return 0;
    }
    return minda_mem_eq_lit(head, sizeof head, "DAA") ||
           minda_mem_eq_lit(head, sizeof head, "GBI");
}

static int looks_like_cdi(FILE *fp, uint64_t size)
{
    unsigned char head[8];
    if (size < sizeof head || minda_read_at(fp, 0, head, sizeof head) != MINDA_OK) {
        return 0;
    }
    return head[0] == 0x01u && head[1] == 0x00u && head[2] == 0x00u &&
           head[3] == 0x00u && (head[4] == 0x02u || head[4] == 0x03u) &&
           head[5] == 0x00u && head[6] == 0x00u && head[7] == 0x00u;
}

static int looks_like_uif(FILE *fp, uint64_t size)
{
    if (size < UIF_TRAILER) {
        return 0;
    }
    unsigned char tail[UIF_TRAILER];
    size_t got = 0;
    if (minda_read_tail(fp, sizeof tail, tail, &got) != MINDA_OK ||
        got != sizeof tail) {
        return 0;
    }
    return memcmp(tail, "bbis", 4) == 0;
}

static int looks_like_nrg(FILE *fp, uint64_t size)
{
    if (size >= NRG2_TRAILER) {
        unsigned char tail[NRG2_TRAILER];
        size_t got = 0;
        if (minda_read_tail(fp, sizeof tail, tail, &got) == MINDA_OK &&
            got == sizeof tail && memcmp(tail, "NER5", 4) == 0) {
            return 1;
        }
    }
    if (size >= NRG1_TRAILER) {
        unsigned char tail[NRG1_TRAILER];
        size_t got = 0;
        if (minda_read_tail(fp, sizeof tail, tail, &got) == MINDA_OK &&
            got == sizeof tail && memcmp(tail, "NERO", 4) == 0) {
            return 1;
        }
    }
    return 0;
}

static int sibling_has_prefix(const char *path, const char *ext,
                              const char *prefix)
{
    char *sib = minda_with_extension(path, ext);
    if (sib == NULL) {
        return 0;
    }
    int match = 0;
    FILE *fp = fopen(sib, "rb");
    if (fp != NULL) {
        size_t n = strlen(prefix);
        unsigned char buf[32];
        if (n <= sizeof buf && fread(buf, 1, n, fp) == n &&
            memcmp(buf, prefix, n) == 0) {
            match = 1;
        }
        (void)fclose(fp);
    }
    free(sib);
    return match;
}

static int sibling_exists(const char *path, const char *ext)
{
    char *sib = minda_with_extension(path, ext);
    if (sib == NULL) {
        return 0;
    }
    FILE *fp = fopen(sib, "rb");
    int exists = (fp != NULL);
    if (fp != NULL) {
        (void)fclose(fp);
    }
    free(sib);
    return exists;
}

static int looks_like_raw_bin(FILE *fp, uint64_t size)
{
    /* CD-ROM Mode 1 sync pattern: 00 FF*10 00. */
    unsigned char head[12];
    if (size < sizeof head || minda_read_at(fp, 0, head, sizeof head) != MINDA_OK) {
        return 0;
    }
    if (head[0] != 0x00u) {
        return 0;
    }
    for (int i = 1; i <= 10; ++i) {
        if (head[i] != 0xFFu) {
            return 0;
        }
    }
    return head[11] == 0x00u;
}

static minda_format_t detect_stream(FILE *fp, const char *path)
{
    uint64_t size = 0;
    if (minda_file_size(fp, &size) != MINDA_OK || size == 0) {
        return MINDA_FORMAT_UNKNOWN;
    }

    /* Container signatures win over the embedded ISO: a UIF or BIN payload
     * may itself contain a valid PVD at sector 16. */
    if (looks_like_daa(fp, size)) { return MINDA_FORMAT_DAA; }
    if (looks_like_uif(fp, size)) { return MINDA_FORMAT_UIF; }
    if (looks_like_nrg(fp, size)) { return MINDA_FORMAT_NRG; }
    if (looks_like_cdi(fp, size)) { return MINDA_FORMAT_CDI; }
    if (looks_like_iso(fp))     { return MINDA_FORMAT_ISO; }
    if (minda_floppy_detect(fp, size)) { return MINDA_FORMAT_FLOPPY; }

    if (path != NULL) {
        if (sibling_has_prefix(path, ".mds", "MEDIA DESCRIPTOR")) {
            return MINDA_FORMAT_MDF;
        }
        if (sibling_exists(path, ".cue")) {
            return MINDA_FORMAT_BINCUE;
        }
        /* Extension hints for containers without a self-contained magic. */
        const char *ext = minda_path_extension(path);
        if (ext != NULL) {
            if (minda_ieq(ext, ".cue")) { return MINDA_FORMAT_BINCUE; }
            if (minda_ieq(ext, ".mds")) { return MINDA_FORMAT_MDF; }
            if (minda_ieq(ext, ".iso")) { return MINDA_FORMAT_ISO; }
        }
    }

    if (looks_like_raw_bin(fp, size)) {
        return MINDA_FORMAT_BINCUE;
    }
    return MINDA_FORMAT_UNKNOWN;
}

minda_status_t minda_detect_format(const char *path, minda_format_t *out_format,
                                   minda_error_t *err)
{
    if (path == NULL || out_format == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "detect",
                               "path and out_format must be non-NULL");
    }
    *out_format = MINDA_FORMAT_UNKNOWN;

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "detect",
                               "cannot open '%s' for reading", path);
    }
    minda_format_t fmt = detect_stream(fp, path);
    (void)fclose(fp);

    *out_format = fmt;
    if (fmt == MINDA_FORMAT_UNKNOWN) {
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT, "detect",
                               "no known disc-image signature in '%s'", path);
    }
    return MINDA_OK;
}

minda_status_t minda_detect_format_lenient(const char *path,
                                           minda_format_t *out_format,
                                           minda_error_t *err)
{
    if (path == NULL || out_format == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "detect",
                               "path and out_format must be non-NULL");
    }
    *out_format = MINDA_FORMAT_UNKNOWN;

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "detect",
                               "cannot open '%s' for reading", path);
    }
    *out_format = detect_stream(fp, path);
    (void)fclose(fp);
    return MINDA_OK;
}

minda_status_t minda_detect_format_from_memory(const void *data, size_t len,
                                               minda_format_t *out_format)
{
    if (data == NULL || out_format == NULL) {
        return MINDA_E_INVALID_ARG;
    }
    const unsigned char *buf = (const unsigned char *)data;
    *out_format = MINDA_FORMAT_UNKNOWN;

    if (len >= 16 &&
        (minda_mem_eq_lit(buf, 16, "DAA") || minda_mem_eq_lit(buf, 16, "GBI"))) {
        *out_format = MINDA_FORMAT_DAA;
        return MINDA_OK;
    }
    if (len >= 8 && buf[0] == 0x01u && buf[1] == 0x00u && buf[2] == 0x00u &&
        buf[3] == 0x00u && (buf[4] == 0x02u || buf[4] == 0x03u) &&
        buf[5] == 0x00u && buf[6] == 0x00u && buf[7] == 0x00u) {
        *out_format = MINDA_FORMAT_CDI;
        return MINDA_OK;
    }
    if (len >= NRG2_TRAILER &&
        memcmp(buf + len - NRG2_TRAILER, "NER5", 4) == 0) {
        *out_format = MINDA_FORMAT_NRG;
        return MINDA_OK;
    }
    if (len >= NRG1_TRAILER &&
        memcmp(buf + len - NRG1_TRAILER, "NERO", 4) == 0) {
        *out_format = MINDA_FORMAT_NRG;
        return MINDA_OK;
    }
    if (len >= UIF_TRAILER &&
        memcmp(buf + len - UIF_TRAILER, "bbis", 4) == 0) {
        *out_format = MINDA_FORMAT_UIF;
        return MINDA_OK;
    }
    if (len >= ISO_PVD_OFFSET + ISO_PVD_LEN) {
        const unsigned char *pvd = buf + ISO_PVD_OFFSET;
        if (pvd[0] == 0x01u && memcmp(pvd + 1, "CD001", 5) == 0) {
            *out_format = MINDA_FORMAT_ISO;
            return MINDA_OK;
        }
    }
    if (minda_floppy_detect_memory(data, len)) {
        *out_format = MINDA_FORMAT_FLOPPY;
        return MINDA_OK;
    }
    return MINDA_OK;
}
