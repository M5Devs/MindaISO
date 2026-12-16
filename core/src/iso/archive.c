/*
 * archive.c - ISO 9660 listing and extraction via libarchive.
 *
 * libarchive is BSD-2-Clause, compatible with both the LGPL core and the GPL
 * module. This file performs no format conversion; callers normalise other
 * containers to a temporary ISO first.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <archive.h>
#include <archive_entry.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define MINDA_MKDIR(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  define MINDA_MKDIR(p) mkdir((p), 0777)
#endif

/* Strip leading "./" and "/" so entries are relative. */
static const char *normalize_path(const char *p)
{
    if (p == NULL) {
        return "";
    }
    while (p[0] == '.' && p[1] == '/') {
        p += 2;
    }
    while (p[0] == '/') {
        ++p;
    }
    return p;
}

static int path_depth(const char *p)
{
    int depth = 1;
    for (const char *c = p; *c != '\0'; ++c) {
        if (*c == '/') {
            ++depth;
        }
    }
    return depth;
}

static int under_subtree(const char *path, const char *subtree)
{
    if (subtree == NULL || subtree[0] == '\0') {
        return 1;
    }
    size_t n = strlen(subtree);
    if (strncmp(path, subtree, n) != 0) {
        return 0;
    }
    return path[n] == '\0' || path[n] == '/';
}

/* Reject absolute paths and any ".." component (path traversal defence). */
static int is_safe_relative(const char *p)
{
    if (p[0] == '/' || p[0] == '\\' || p[0] == '\0') {
        return 0;
    }
    const char *seg = p;
    while (*seg != '\0') {
        const char *end = seg;
        while (*end != '\0' && *end != '/' && *end != '\\') {
            ++end;
        }
        size_t len = (size_t)(end - seg);
        if (len == 2 && seg[0] == '.' && seg[1] == '.') {
            return 0;
        }
        seg = (*end != '\0') ? end + 1 : end;
    }
    return 1;
}

#if defined(_WIN32)
static void to_forward_slashes(char *path)
{
    for (; *path != '\0'; ++path) {
        if (*path == '\\') {
            *path = '/';
        }
    }
}
#endif

static int ensure_dir(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return 0;
    }
    if (minda_file_exists(path)) {
        return 1;
    }
    if (MINDA_MKDIR(path) == 0) {
        return 1;
    }
    return errno == EEXIST;
}

minda_status_t minda_archive_list(const char *iso_path,
                                  const minda_list_options_t *options,
                                  minda_entry_fn callback, void *user,
                                  minda_error_t *err)
{
    if (iso_path == NULL || callback == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "list",
                               "path and callback must be non-NULL");
    }
    int recursive = (options == NULL) ? 1 : options->recursive;
    int include_hidden = (options == NULL) ? 0 : options->include_hidden;
    const char *subtree = (options == NULL) ? NULL : options->subtree;

    struct archive *a = archive_read_new();
    if (a == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "list", "out of memory");
    }
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);

    if (archive_read_open_filename(a, iso_path, 64 * 1024) != ARCHIVE_OK) {
        const char *msg = archive_error_string(a);
        minda_status_t st = minda_set_error(err, MINDA_E_IO, "list",
                                            "cannot read '%s': %s", iso_path,
                                            msg != NULL ? msg : "unknown");
        archive_read_free(a);
        return st;
    }

    struct archive_entry *entry;
    minda_status_t st = MINDA_OK;
    while (archive_read_next_header(a, &entry) == ARCHIVE_OK) {
        const char *path = normalize_path(archive_entry_pathname(entry));
        if (path[0] == '\0' || strcmp(path, ".") == 0) {
            (void)archive_read_data_skip(a);
            continue;
        }
        if (!recursive && path_depth(path) > 1) {
            (void)archive_read_data_skip(a);
            continue;
        }
        if (!under_subtree(path, subtree)) {
            (void)archive_read_data_skip(a);
            continue;
        }
        if (!include_hidden && path[0] == '.') {
            (void)archive_read_data_skip(a);
            continue;
        }

        minda_entry_t e;
        memset(&e, 0, sizeof e);
        size_t plen = strlen(path);
        if (plen >= sizeof e.path) {
            plen = sizeof e.path - 1;
        }
        memcpy(e.path, path, plen);
        e.path[plen] = '\0';
        e.size = (uint64_t)archive_entry_size(entry);
        e.mtime_unix = (int64_t)archive_entry_mtime(entry);

        unsigned int ft = (unsigned int)archive_entry_filetype(entry);
        if (ft == (unsigned int)AE_IFDIR) {
            e.flags |= MINDA_ENTRY_DIR;
        } else if (ft == (unsigned int)AE_IFLNK) {
            e.flags |= MINDA_ENTRY_SYMLINK;
        }
        const char *base = strrchr(e.path, '/');
        base = (base != NULL) ? base + 1 : e.path;
        if (base[0] == '.') {
            e.flags |= MINDA_ENTRY_HIDDEN;
        }
        if ((archive_entry_perm(entry) & 0111) != 0) {
            e.flags |= MINDA_ENTRY_EXECUTABLE;
        }

        st = callback(&e, user);
        (void)archive_read_data_skip(a);
        if (st != MINDA_OK) {
            break;
        }
    }
    if (st == MINDA_OK && archive_errno(a) != 0 &&
        archive_error_string(a) != NULL) {
        st = minda_set_error(err, MINDA_E_CORRUPT, "list",
                             "error reading '%s': %s", iso_path,
                             archive_error_string(a));
    }
    archive_read_free(a);
    return st;
}

static int copy_data(struct archive *a, struct archive *ext,
                     minda_error_t *err)
{
    const void *buff;
    size_t size;
    la_int64_t offset;
    for (;;) {
        int r = archive_read_data_block(a, &buff, &size, &offset);
        if (r == ARCHIVE_EOF) {
            return 1;
        }
        if (r != ARCHIVE_OK) {
            minda_set_error(err, MINDA_E_CORRUPT, "extract", "%s",
                            archive_error_string(a));
            return 0;
        }
        if (archive_write_data_block(ext, buff, size, offset) != ARCHIVE_OK) {
            minda_set_error(err, MINDA_E_IO, "extract", "%s",
                            archive_error_string(ext));
            return 0;
        }
    }
}

minda_status_t minda_archive_extract(const char *iso_path, const char *dest_dir,
                                     const minda_extract_options_t *options,
                                     minda_error_t *err)
{
    if (iso_path == NULL || dest_dir == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "extract",
                               "path and destination directory are required");
    }
    if (!ensure_dir(dest_dir)) {
        return minda_set_error(err, MINDA_E_IO, "extract",
                               "cannot create destination '%s'", dest_dir);
    }

    int overwrite = (options == NULL) ? 0 : options->overwrite;
    int preserve = (options == NULL) ? 1 : options->preserve_mtime;
    const char *filter = (options == NULL) ? NULL : options->path_filter;

    struct archive *a = archive_read_new();
    struct archive *ext = archive_write_disk_new();
    if (a == NULL || ext == NULL) {
        archive_read_free(a);
        archive_write_free(ext);
        return minda_set_error(err, MINDA_E_NOMEM, "extract", "out of memory");
    }
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);

    int flags = ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_SECURE_NODOTDOT |
                ARCHIVE_EXTRACT_SECURE_SYMLINKS;
    if (preserve) {
        flags |= ARCHIVE_EXTRACT_TIME;
    }
    if (overwrite) {
        flags |= ARCHIVE_EXTRACT_UNLINK;
    } else {
        flags |= ARCHIVE_EXTRACT_NO_OVERWRITE;
    }
    archive_write_disk_set_options(ext, flags);
    archive_write_disk_set_standard_lookup(ext);

    if (archive_read_open_filename(a, iso_path, 64 * 1024) != ARCHIVE_OK) {
        minda_status_t st = minda_set_error(err, MINDA_E_IO, "extract",
                                            "cannot read '%s': %s", iso_path,
                                            archive_error_string(a));
        archive_read_free(a);
        archive_write_free(ext);
        return st;
    }

    minda_status_t st = MINDA_OK;
    struct archive_entry *entry;
    while (archive_read_next_header(a, &entry) == ARCHIVE_OK) {
        const char *path = normalize_path(archive_entry_pathname(entry));
        if (path[0] == '\0' || strcmp(path, ".") == 0) {
            (void)archive_read_data_skip(a);
            continue;
        }
        if (!under_subtree(path, filter)) {
            (void)archive_read_data_skip(a);
            continue;
        }
        if (!is_safe_relative(path)) {
            (void)archive_read_data_skip(a);
            continue; /* silently skip unsafe entries */
        }

        size_t need = strlen(dest_dir) + strlen(path) + 2;
        char *full = (char *)malloc(need);
        if (full == NULL) {
            st = minda_set_error(err, MINDA_E_NOMEM, "extract", "out of memory");
            break;
        }
        (void)snprintf(full, need, "%s/%s", dest_dir, path);
#if defined(_WIN32)
        to_forward_slashes(full);
#endif
        archive_entry_set_pathname(entry, full);

        if (archive_write_header(ext, entry) != ARCHIVE_OK) {
            st = minda_set_error(err, MINDA_E_IO, "extract", "%s",
                                 archive_error_string(ext));
            free(full);
            break;
        }
        if (!copy_data(a, ext, err)) {
            st = err != NULL ? err->code : MINDA_E_IO;
            free(full);
            break;
        }
        (void)archive_write_finish_entry(ext);
        free(full);
    }
    if (st == MINDA_OK && archive_errno(a) != 0 &&
        archive_error_string(a) != NULL) {
        st = minda_set_error(err, MINDA_E_CORRUPT, "extract",
                             "error reading '%s': %s", iso_path,
                             archive_error_string(a));
    }

    archive_read_free(a);
    archive_write_free(ext);
    return st;
}
