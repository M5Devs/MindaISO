/*
 * minda_internal.h - private helpers and the internal format-handler
 * registry shared across libmindaiso translation units. Not installed and
 * not part of the public ABI.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#ifndef MINDA_INTERNAL_H
#define MINDA_INTERNAL_H

#include "mindaiso.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Error + small helpers                                              */
/* ------------------------------------------------------------------ */
minda_status_t minda_set_error(minda_error_t *err, minda_status_t code,
                               const char *context, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 4, 5)))
#endif
    ;

int         minda_ieq(const char *a, const char *b);
const char *minda_path_extension(const char *path);
char       *minda_with_extension(const char *path, const char *ext);
int         minda_mem_eq_lit(const unsigned char *buf, size_t len, const char *lit);

minda_status_t minda_file_size(FILE *fp, uint64_t *out_size);
minda_status_t minda_read_at(FILE *fp, uint64_t offset, void *buf, size_t len);
minda_status_t minda_read_tail(FILE *fp, size_t len, void *buf, size_t *out_read);
minda_status_t minda_read_exact(FILE *fp, void *buf, size_t len, minda_error_t *err);
int            minda_file_exists(const char *path);

/* Explicit little-/big-endian loads (host-endian independent). */
uint32_t minda_le32(const unsigned char *p);
uint64_t minda_le64(const unsigned char *p);
uint32_t minda_be32(const unsigned char *p);
uint64_t minda_be64(const unsigned char *p);

/* ------------------------------------------------------------------ */
/* Progress reporting                                                 */
/* ------------------------------------------------------------------ */
typedef struct minda_progress_ctx {
    minda_progress_fn fn;
    void *user;
    minda_progress_stage_t stage;
} minda_progress_ctx_t;

void minda_progress_init(minda_progress_ctx_t *ctx, minda_progress_fn fn,
                         void *user, minda_progress_stage_t stage);

/* Returns 1 if the callback asked to cancel, 0 otherwise. */
int minda_progress_report(minda_progress_ctx_t *ctx, uint64_t processed,
                          uint64_t total, const char *message);

/* ------------------------------------------------------------------ */
/* Output file abstraction                                            */
/* ------------------------------------------------------------------ */
typedef struct minda_out {
    FILE    *fp;
    uint64_t written;
    char     path[1024];
} minda_out_t;

minda_status_t minda_out_open(minda_out_t *out, const char *dst, int overwrite,
                              minda_error_t *err);
minda_status_t minda_out_write(minda_out_t *out, const void *buf, size_t len,
                               minda_error_t *err);
minda_status_t minda_out_write_at(minda_out_t *out, uint64_t offset,
                                  const void *buf, size_t len, minda_error_t *err);
minda_status_t minda_out_truncate(minda_out_t *out, uint64_t size,
                                  minda_error_t *err);
/* keep=0 removes the partially written file. */
minda_status_t minda_out_close(minda_out_t *out, int keep, minda_error_t *err);

/* Replace dst with src. Handles Windows replace semantics and cross-device
 * moves by copying next to dst first. */
minda_status_t minda_replace_file(const char *src, const char *dst,
                                  minda_error_t *err);

/* Create a unique temp file path (file is created empty). */
minda_status_t minda_temp_path(const char *prefix, char *buf, size_t buflen);
minda_status_t minda_temp_dir(const char *prefix, char *buf, size_t buflen);

/* ------------------------------------------------------------------ */
/* Sector layout normalisation                                        */
/* ------------------------------------------------------------------ */
typedef enum minda_sector_layout {
    MINDA_SEC_2048 = 0,     /* raw 2048-byte user data                    */
    MINDA_SEC_2352_MODE1,   /* 2352: 16-byte header + 2048 data           */
    MINDA_SEC_2352_MODE2,   /* 2352: 24-byte header + 2048 data (form 1)  */
    MINDA_SEC_2336_MODE2    /* 2336: 8-byte subheader + 2048 data         */
} minda_sector_layout_t;

/* Copies 2048 bytes of user data out of one raw sector. Returns 1 on
 * success, 0 if the sector has no extractable user data (e.g. audio). */
int minda_sector_to_2048(const unsigned char *src, minda_sector_layout_t layout,
                         unsigned char out[2048]);

/* Detect the sector layout of a raw stream by inspecting sector 0/1. */
minda_sector_layout_t minda_detect_sector_layout(FILE *fp, uint32_t *out_size);

/* ------------------------------------------------------------------ */
/* Pluggable format-handler registry (immutable const table)          */
/* ------------------------------------------------------------------ */
typedef struct minda_handler_ctx {
    const char          *src_path;
    const char          *companion_path;
    int                  track_index;   /* 0 = auto */
    minda_progress_fn    progress;
    void                *progress_user;
} minda_handler_ctx_t;

typedef struct minda_format_handler {
    minda_format_t format;
    const char    *name;
    /* Normalise the source to a canonical ISO 9660 file at dst. NULL if the
     * handler cannot produce an ISO. */
    minda_status_t (*to_iso)(const minda_handler_ctx_t *ctx, const char *dst,
                             int overwrite, minda_error_t *err);
    /* Fill image metadata without a full conversion. May be NULL. */
    minda_status_t (*probe)(const minda_handler_ctx_t *ctx,
                            minda_image_info_t *info, minda_error_t *err);
    /* Optional native list/extract/edit. NULL = convert to ISO first. */
    minda_status_t (*list)(const minda_handler_ctx_t *ctx,
                           const minda_list_options_t *options,
                           minda_entry_fn callback, void *user,
                           minda_error_t *err);
    minda_status_t (*extract)(const minda_handler_ctx_t *ctx,
                              const char *dest_dir,
                              const minda_extract_options_t *options,
                              minda_error_t *err);
    minda_status_t (*add)(const char *image_path, const char *host_path,
                          const char *dest_path,
                          const minda_edit_options_t *options,
                          minda_error_t *err);
    minda_status_t (*remove)(const char *image_path, const char *dest_path,
                             const minda_edit_options_t *options,
                             minda_error_t *err);
} minda_format_handler_t;

/* Returns the handler for a format, or NULL if none is registered. */
const minda_format_handler_t *minda_handler_for(minda_format_t format);

/* ------------------------------------------------------------------ */
/* Floppy / FAT backend (core, LGPL)                                  */
/* ------------------------------------------------------------------ */
int minda_floppy_detect(FILE *fp, uint64_t size);
int minda_floppy_detect_memory(const void *data, size_t len);
minda_status_t minda_floppy_probe(const minda_handler_ctx_t *ctx,
                                  minda_image_info_t *info, minda_error_t *err);
minda_status_t minda_floppy_list(const minda_handler_ctx_t *ctx,
                                 const minda_list_options_t *options,
                                 minda_entry_fn callback, void *user,
                                 minda_error_t *err);
minda_status_t minda_floppy_extract(const minda_handler_ctx_t *ctx,
                                    const char *dest_dir,
                                    const minda_extract_options_t *options,
                                    minda_error_t *err);
minda_status_t minda_floppy_add(const char *image_path, const char *host_path,
                                const char *dest_path,
                                const minda_edit_options_t *options,
                                minda_error_t *err);
minda_status_t minda_floppy_remove(const char *image_path,
                                   const char *dest_path,
                                   const minda_edit_options_t *options,
                                   minda_error_t *err);

/* ------------------------------------------------------------------ */
/* ISO 9660 PVD probe (core, LGPL)                                    */
/* ------------------------------------------------------------------ */
minda_status_t minda_iso_probe(const char *path, minda_image_info_t *info,
                               minda_error_t *err);

/* ------------------------------------------------------------------ */
/* libarchive-backed listing/extraction of an ISO (core, LGPL)         */
/* ------------------------------------------------------------------ */
minda_status_t minda_archive_list(const char *iso_path,
                                  const minda_list_options_t *options,
                                  minda_entry_fn callback, void *user,
                                  minda_error_t *err);
minda_status_t minda_archive_extract(const char *iso_path, const char *dest_dir,
                                     const minda_extract_options_t *options,
                                     minda_error_t *err);

/* ------------------------------------------------------------------ */
/* libisofs-backed ISO editing (GPL module)                            */
/* ------------------------------------------------------------------ */
#ifdef MINDA_ENABLE_GPL
minda_status_t minda_isofs_add(const char *iso_path, const char *host_path,
                               const char *image_path,
                               const minda_edit_options_t *options,
                               minda_error_t *err);
minda_status_t minda_isofs_remove(const char *iso_path, const char *image_path,
                                  const minda_edit_options_t *options,
                                  minda_error_t *err);
#endif

#endif /* MINDA_INTERNAL_H */
