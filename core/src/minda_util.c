/*
 * minda_util.c - small, dependency-free helpers used across libmindaiso.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  define MINDA_FSEEK _fseeki64
#  define MINDA_FTELL _ftelli64
#else
#  define MINDA_FSEEK fseeko
#  define MINDA_FTELL ftello
#endif

minda_status_t minda_set_error(minda_error_t *err, minda_status_t code,
                               const char *context, const char *fmt, ...)
{
    if (err != NULL) {
        err->code = code;
        err->message[0] = '\0';
        err->context[0] = '\0';
        if (context != NULL) {
            (void)snprintf(err->context, sizeof err->context, "%s", context);
        }
        if (fmt != NULL) {
            va_list ap;
            va_start(ap, fmt);
            (void)vsnprintf(err->message, sizeof err->message, fmt, ap);
            va_end(ap);
        }
    }
    return code;
}

int minda_ieq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return a == b;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

const char *minda_path_extension(const char *path)
{
    if (path == NULL) {
        return NULL;
    }
    const char *dot = NULL;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '.') {
            dot = p;
        } else if (*p == '/' || *p == '\\') {
            dot = NULL; /* a dot before a separator is not an extension */
        }
    }
    return dot;
}

char *minda_with_extension(const char *path, const char *ext)
{
    if (path == NULL || ext == NULL) {
        return NULL;
    }
    const char *dot = minda_path_extension(path);
    size_t stem = (dot != NULL) ? (size_t)(dot - path) : strlen(path);
    size_t extlen = strlen(ext);
    char *out = (char *)malloc(stem + extlen + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, path, stem);
    memcpy(out + stem, ext, extlen + 1);
    return out;
}

minda_status_t minda_file_size(FILE *fp, uint64_t *out_size)
{
    if (fp == NULL || out_size == NULL) {
        return MINDA_E_INVALID_ARG;
    }
    long long cur = (long long)MINDA_FTELL(fp);
    if (cur < 0 || MINDA_FSEEK(fp, 0, SEEK_END) != 0) {
        return MINDA_E_IO;
    }
    long long end = (long long)MINDA_FTELL(fp);
    if (end < 0 || MINDA_FSEEK(fp, cur, SEEK_SET) != 0) {
        return MINDA_E_IO;
    }
    *out_size = (uint64_t)end;
    return MINDA_OK;
}

minda_status_t minda_read_at(FILE *fp, uint64_t offset, void *buf, size_t len)
{
    if (fp == NULL || buf == NULL) {
        return MINDA_E_INVALID_ARG;
    }
    if (MINDA_FSEEK(fp, (long long)offset, SEEK_SET) != 0) {
        return MINDA_E_IO;
    }
    if (len != 0 && fread(buf, 1, len, fp) != len) {
        return MINDA_E_IO;
    }
    return MINDA_OK;
}

minda_status_t minda_read_tail(FILE *fp, size_t len, void *buf, size_t *out_read)
{
    if (fp == NULL || buf == NULL) {
        return MINDA_E_INVALID_ARG;
    }
    uint64_t size = 0;
    minda_status_t st = minda_file_size(fp, &size);
    if (st != MINDA_OK) {
        return st;
    }
    size_t want = len;
    uint64_t start = 0;
    if (size > (uint64_t)len) {
        start = size - (uint64_t)len;
    } else {
        want = (size_t)size;
    }
    st = minda_read_at(fp, start, buf, want);
    if (st != MINDA_OK) {
        return st;
    }
    if (out_read != NULL) {
        *out_read = want;
    }
    return MINDA_OK;
}

int minda_mem_eq_lit(const unsigned char *buf, size_t len, const char *lit)
{
    size_t n = strlen(lit);
    if (buf == NULL || len < n) {
        return 0;
    }
    return memcmp(buf, lit, n) == 0;
}

minda_status_t minda_read_exact(FILE *fp, void *buf, size_t len, minda_error_t *err)
{
    if (fp == NULL || (buf == NULL && len != 0)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "read",
                               "invalid stream or buffer");
    }
    if (len != 0 && fread(buf, 1, len, fp) != len) {
        return minda_set_error(err, MINDA_E_CORRUPT, "read",
                               "unexpected end of file (wanted %llu bytes)",
                               (unsigned long long)len);
    }
    return MINDA_OK;
}

int minda_file_exists(const char *path)
{
    if (path == NULL) {
        return 0;
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0;
    }
    (void)fclose(fp);
    return 1;
}

uint32_t minda_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

uint64_t minda_le64(const unsigned char *p)
{
    return (uint64_t)minda_le32(p) | ((uint64_t)minda_le32(p + 4) << 32);
}

uint32_t minda_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

uint64_t minda_be64(const unsigned char *p)
{
    return ((uint64_t)minda_be32(p) << 32) | (uint64_t)minda_be32(p + 4);
}
