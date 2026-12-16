/*
 * minda_io.c - output files, progress reporting, temp files and raw-sector
 * normalisation. Pure LGPL, no global mutable state.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#  define _DEFAULT_SOURCE
#endif
#include "minda_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <io.h>
#  define MINDA_FSEEK _fseeki64
#else
#  include <sys/stat.h>
#  include <unistd.h>
#  define MINDA_FSEEK fseeko
#endif

void minda_progress_init(minda_progress_ctx_t *ctx, minda_progress_fn fn,
                         void *user, minda_progress_stage_t stage)
{
    if (ctx == NULL) {
        return;
    }
    ctx->fn = fn;
    ctx->user = user;
    ctx->stage = stage;
}

int minda_progress_report(minda_progress_ctx_t *ctx, uint64_t processed,
                          uint64_t total, const char *message)
{
    if (ctx == NULL || ctx->fn == NULL) {
        return 0;
    }
    minda_progress_t p;
    p.stage = ctx->stage;
    p.processed = processed;
    p.total = total;
    p.message = message;
    return ctx->fn(&p, ctx->user) != 0;
}

minda_status_t minda_out_open(minda_out_t *out, const char *dst, int overwrite,
                              minda_error_t *err)
{
    if (out == NULL || dst == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "open-output",
                               "output struct and path must be non-NULL");
    }
    memset(out, 0, sizeof *out);
    if (strlen(dst) >= sizeof out->path) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "open-output",
                               "output path too long");
    }
    if (!overwrite && minda_file_exists(dst)) {
        return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "open-output",
                               "'%s' already exists (overwrite disabled)", dst);
    }
    out->fp = fopen(dst, "wb");
    if (out->fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "open-output",
                               "cannot create '%s'", dst);
    }
    memcpy(out->path, dst, strlen(dst) + 1);
    return MINDA_OK;
}

minda_status_t minda_out_write(minda_out_t *out, const void *buf, size_t len,
                               minda_error_t *err)
{
    if (out == NULL || out->fp == NULL) {
        return minda_set_error(err, MINDA_E_STATE, "write-output",
                               "output is not open");
    }
    if (len != 0 && fwrite(buf, 1, len, out->fp) != len) {
        return minda_set_error(err, MINDA_E_IO, "write-output",
                               "short write to '%s'", out->path);
    }
    out->written += (uint64_t)len;
    return MINDA_OK;
}

minda_status_t minda_out_write_at(minda_out_t *out, uint64_t offset,
                                  const void *buf, size_t len, minda_error_t *err)
{
    if (out == NULL || out->fp == NULL) {
        return minda_set_error(err, MINDA_E_STATE, "write-output",
                               "output is not open");
    }
    if (MINDA_FSEEK(out->fp, (long long)offset, SEEK_SET) != 0) {
        return minda_set_error(err, MINDA_E_IO, "write-output",
                               "seek failed in '%s'", out->path);
    }
    if (len != 0 && fwrite(buf, 1, len, out->fp) != len) {
        return minda_set_error(err, MINDA_E_IO, "write-output",
                               "short write to '%s'", out->path);
    }
    if (offset + (uint64_t)len > out->written) {
        out->written = offset + (uint64_t)len;
    }
    return MINDA_OK;
}

minda_status_t minda_out_truncate(minda_out_t *out, uint64_t size,
                                  minda_error_t *err)
{
    if (out == NULL || out->fp == NULL) {
        return minda_set_error(err, MINDA_E_STATE, "truncate",
                               "output is not open");
    }
    if (fflush(out->fp) != 0) {
        return minda_set_error(err, MINDA_E_IO, "truncate",
                               "flush failed for '%s'", out->path);
    }
#if defined(_WIN32)
    if (_chsize_s(_fileno(out->fp), (long long)size) != 0) {
        return minda_set_error(err, MINDA_E_IO, "truncate",
                               "cannot resize '%s'", out->path);
    }
#else
    if (ftruncate(fileno(out->fp), (off_t)size) != 0) {
        return minda_set_error(err, MINDA_E_IO, "truncate",
                               "cannot resize '%s'", out->path);
    }
#endif
    return MINDA_OK;
}

minda_status_t minda_out_close(minda_out_t *out, int keep, minda_error_t *err)
{
    if (out == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "close-output",
                               "output is NULL");
    }
    minda_status_t st = MINDA_OK;
    if (out->fp != NULL) {
        if (fclose(out->fp) != 0) {
            st = minda_set_error(err, MINDA_E_IO, "close-output",
                                 "flush/close failed for '%s'", out->path);
        }
        out->fp = NULL;
    }
    if (!keep && out->path[0] != '\0') {
        (void)remove(out->path);
    }
    return st;
}

static int minda_copy_file_bytes(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (in == NULL) {
        return 0;
    }
    FILE *out = fopen(dst, "wb");
    if (out == NULL) {
        (void)fclose(in);
        return 0;
    }
    unsigned char buf[64 * 1024];
    int ok = 1;
    for (;;) {
        size_t n = fread(buf, 1, sizeof buf, in);
        if (n != 0 && fwrite(buf, 1, n, out) != n) {
            ok = 0;
            break;
        }
        if (n < sizeof buf) {
            if (ferror(in)) {
                ok = 0;
            }
            break;
        }
    }
    if (fflush(out) != 0) {
        ok = 0;
    }
    if (fclose(out) != 0) {
        ok = 0;
    }
    (void)fclose(in);
    return ok;
}

minda_status_t minda_replace_file(const char *src, const char *dst,
                                  minda_error_t *err)
{
    if (src == NULL || dst == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "replace-file",
                               "source and destination must be non-NULL");
    }
    if (strcmp(src, dst) == 0) {
        return MINDA_OK;
    }
#if defined(_WIN32)
    if (MoveFileExA(src, dst, MOVEFILE_REPLACE_EXISTING |
                                  MOVEFILE_COPY_ALLOWED) != 0) {
        return MINDA_OK;
    }
#else
    if (rename(src, dst) == 0) {
        return MINDA_OK;
    }
#endif
    /* Cross-device rename, or a Windows sharing violation: copy beside the
     * destination and then replace it, so a failed copy never destroys dst. */
    char tmp[2048];
    int n = snprintf(tmp, sizeof tmp, "%s.mindaiso-new", dst);
    if (n < 0 || (size_t)n >= sizeof tmp) {
        return minda_set_error(err, MINDA_E_LIMIT, "replace-file",
                               "destination path too long");
    }
    (void)remove(tmp);
    if (!minda_copy_file_bytes(src, tmp)) {
        (void)remove(tmp);
        return minda_set_error(err, MINDA_E_IO, "replace-file",
                               "cannot copy '%s' to '%s'", src, dst);
    }
#if defined(_WIN32)
    if (MoveFileExA(tmp, dst, MOVEFILE_REPLACE_EXISTING |
                                   MOVEFILE_COPY_ALLOWED) == 0) {
        (void)remove(tmp);
        return minda_set_error(err, MINDA_E_IO, "replace-file",
                               "cannot replace '%s'", dst);
    }
#else
    if (rename(tmp, dst) != 0) {
        (void)remove(tmp);
        return minda_set_error(err, MINDA_E_IO, "replace-file",
                               "cannot replace '%s'", dst);
    }
#endif
    (void)remove(src);
    return MINDA_OK;
}

minda_status_t minda_temp_path(const char *prefix, char *buf, size_t buflen)
{
    if (buf == NULL || buflen < 32) {
        return MINDA_E_INVALID_ARG;
    }
    const char *tag = (prefix != NULL) ? prefix : "mindaiso";
#if defined(_WIN32)
    char tmpdir[MAX_PATH];
    DWORD n = GetTempPathA((DWORD)sizeof tmpdir, tmpdir);
    if (n == 0 || n >= sizeof tmpdir) {
        return MINDA_E_IO;
    }
    char name[MAX_PATH];
    if (GetTempFileNameA(tmpdir, "mda", 0, name) == 0) {
        return MINDA_E_IO;
    }
    if (strlen(name) + 1 > buflen) {
        (void)DeleteFileA(name);
        return MINDA_E_LIMIT;
    }
    memcpy(buf, name, strlen(name) + 1);
    for (char *p = buf; *p != '\0'; ++p) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    (void)tag;
    return MINDA_OK;
#else
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    int n = snprintf(buf, buflen, "%s/%s-XXXXXX", tmpdir, tag);
    if (n < 0 || (size_t)n >= buflen) {
        return MINDA_E_LIMIT;
    }
    int fd = mkstemp(buf);
    if (fd < 0) {
        return MINDA_E_IO;
    }
    (void)close(fd);
    return MINDA_OK;
#endif
}

minda_status_t minda_temp_dir(const char *prefix, char *buf, size_t buflen)
{
    if (buf == NULL || buflen < 32) {
        return MINDA_E_INVALID_ARG;
    }
    const char *tag = (prefix != NULL) ? prefix : "mindaiso";
#if defined(_WIN32)
    char tmpdir[MAX_PATH];
    DWORD n = GetTempPathA((DWORD)sizeof tmpdir, tmpdir);
    if (n == 0 || n >= sizeof tmpdir) {
        return MINDA_E_IO;
    }
    char name[MAX_PATH];
    if (GetTempFileNameA(tmpdir, "mda", 0, name) == 0) {
        return MINDA_E_IO;
    }
    if (!DeleteFileA(name)) {
        return MINDA_E_IO;
    }
    if (!CreateDirectoryA(name, NULL)) {
        return MINDA_E_IO;
    }
    if (strlen(name) + 1 > buflen) {
        (void)RemoveDirectoryA(name);
        return MINDA_E_LIMIT;
    }
    memcpy(buf, name, strlen(name) + 1);
    for (char *p = buf; *p != '\0'; ++p) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    (void)tag;
    return MINDA_OK;
#else
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    int n = snprintf(buf, buflen, "%s/%s-XXXXXX", tmpdir, tag);
    if (n < 0 || (size_t)n >= buflen) {
        return MINDA_E_LIMIT;
    }
    int fd = mkstemp(buf);
    if (fd < 0) {
        return MINDA_E_IO;
    }
    (void)close(fd);
    if (unlink(buf) != 0) {
        return MINDA_E_IO;
    }
    if (mkdir(buf, 0700) != 0) {
        return MINDA_E_IO;
    }
    return MINDA_OK;
#endif
}

int minda_sector_to_2048(const unsigned char *src, minda_sector_layout_t layout,
                         unsigned char out[2048])
{
    if (src == NULL || out == NULL) {
        return 0;
    }
    switch (layout) {
    case MINDA_SEC_2048:
        memcpy(out, src, 2048);
        return 1;
    case MINDA_SEC_2352_MODE1:
        memcpy(out, src + 16, 2048);
        return 1;
    case MINDA_SEC_2352_MODE2: {
        /* Subheader at +16; user data begins at +24 (form 1 = 2048 bytes). */
        memcpy(out, src + 24, 2048);
        return 1;
    }
    case MINDA_SEC_2336_MODE2:
        memcpy(out, src + 8, 2048);
        return 1;
    default:
        return 0;
    }
}

static int has_cd_sync(const unsigned char *s)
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

minda_sector_layout_t minda_detect_sector_layout(FILE *fp, uint32_t *out_size)
{
    unsigned char buf[16];
    if (out_size != NULL) {
        *out_size = 0;
    }
    if (fp == NULL) {
        return MINDA_SEC_2048;
    }
    if (minda_read_at(fp, 0, buf, sizeof buf) == MINDA_OK && has_cd_sync(buf)) {
        if (out_size != NULL) {
            *out_size = 2352;
        }
        return (buf[15] == 0x02u) ? MINDA_SEC_2352_MODE2 : MINDA_SEC_2352_MODE1;
    }
    if (minda_read_at(fp, 2352, buf, sizeof buf) == MINDA_OK && has_cd_sync(buf)) {
        if (out_size != NULL) {
            *out_size = 2352;
        }
        return MINDA_SEC_2352_MODE1;
    }
    if (out_size != NULL) {
        *out_size = 2048;
    }
    return MINDA_SEC_2048;
}
