/*
 * isofs_edit.c - ISO 9660 editing on top of libisofs.
 *
 * Editing is implemented as extract -> mutate -> re-master. libisofs 1.5.6's
 * iso_image_import() crashes on this platform for every ISO (including plain
 * ones made by genisoimage), so we avoid it: libarchive unpacks the image to a
 * temporary tree, the tree is changed, and libisofs masters a fresh image.
 *
 * Rock Ridge and Joliet are re-enabled on output. El Torito boot records are
 * not preserved by this path (documented Phase 1 limitation).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "minda_internal.h"
#include "eltorito.h"

#include <ctype.h>
#include <stdint.h>
#include <sys/types.h>

#include <libburn/libburn.h>
#include <libisofs/libisofs.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#  define MINDA_MKDIR(p) _mkdir(p)
#else
#  include <dirent.h>
#  include <unistd.h>
#  define MINDA_MKDIR(p) mkdir((p), 0777)
#endif

#define MINDA_PATH_MAX 4096

static void local_burn_source_free(struct burn_source *src)
{
    if (src == NULL) {
        return;
    }
    if (--src->refcount <= 0) {
        if (src->free_data != NULL) {
            src->free_data(src);
        }
        free(src);
    }
}

static int burn_read(struct burn_source *src, unsigned char *buf, int size)
{
    if (src->read != NULL) {
        return src->read(src, buf, size);
    }
    if (src->read_xt != NULL) {
        return src->read_xt(src, buf, size);
    }
    return -1;
}

static int path_join(char *out, size_t n, const char *a, const char *b)
{
    if (out == NULL || n == 0 || a == NULL || b == NULL) {
        return 0;
    }
    size_t len = strlen(a);
    int m = snprintf(out, n, "%s%s%s", a,
                     (len > 0 && (a[len - 1] == '/' || a[len - 1] == '\\'))
                         ? ""
                         : "/",
                     b);
    return m > 0 && (size_t)m < n;
}

/* Normalise an image path to a relative, forward-slash path. */
static int normalize_image_path(const char *in, char *out, size_t n)
{
    if (in == NULL || out == NULL || n == 0) {
        return 0;
    }
    size_t o = 0;
    const char *p = in;
    while (*p == '/' || *p == '\\') {
        ++p;
    }
    for (; *p != '\0'; ++p) {
        char c = (*p == '\\') ? '/' : *p;
        if (c == '/') {
            if (o == 0 || out[o - 1] == '/') {
                continue;
            }
        }
        if (o + 1 >= n) {
            return 0;
        }
        out[o++] = c;
    }
    while (o > 0 && out[o - 1] == '/') {
        --o;
    }
    out[o] = '\0';
    if (o == 0 || strcmp(out, ".") == 0) {
        return 0;
    }
    /* Reject traversal. */
    const char *q = out;
    while (*q != '\0') {
        const char *end = strchr(q, '/');
        size_t seg = (end != NULL) ? (size_t)(end - q) : strlen(q);
        if (seg == 2 && q[0] == '.' && q[1] == '.') {
            return 0;
        }
        if (end == NULL) {
            break;
        }
        q = end + 1;
    }
    return 1;
}

static int path_exists(const char *path)
{
#if defined(_WIN32)
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

static int path_is_dir(const char *path)
{
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int ensure_dir(const char *path)
{
    if (path_exists(path)) {
        return path_is_dir(path);
    }
    return MINDA_MKDIR(path) == 0 || errno == EEXIST;
}

static int ensure_parents(const char *path)
{
    char tmp[MINDA_PATH_MAX];
    if (strlen(path) + 1 > sizeof tmp) {
        return 0;
    }
    memcpy(tmp, path, strlen(path) + 1);
    char *start = tmp;
#if defined(_WIN32)
    if (isalpha((unsigned char)tmp[0]) && tmp[1] == ':') {
        start = tmp + 2; /* skip the C: drive prefix */
    } else if (tmp[0] == '\\' && tmp[1] == '\\') {
        char *share = strchr(tmp + 2, '\\');
        start = (share != NULL) ? share + 1 : tmp + strlen(tmp);
    }
#endif
    char *p = start;
    if (*p != '\0') {
        ++p;
    }
    for (; *p != '\0'; ++p) {
        if (*p != '/' && *p != '\\') {
            continue;
        }
        char sep = *p;
        *p = '\0';
        int ok = ensure_dir(tmp);
        *p = sep;
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

static void force_remove_file(const char *path)
{
#if defined(_WIN32)
    (void)SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    (void)DeleteFileA(path);
#else
    (void)chmod(path, 0600);
    (void)unlink(path);
#endif
}

static void remove_tree(const char *path)
{
    if (!path_exists(path)) {
        return;
    }
    if (!path_is_dir(path)) {
        force_remove_file(path);
        return;
    }
#if defined(_WIN32)
    char pattern[MINDA_PATH_MAX];
    if (!path_join(pattern, sizeof pattern, path, "*")) {
        return;
    }
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            char child[MINDA_PATH_MAX];
            if (path_join(child, sizeof child, path, fd.cFileName)) {
                remove_tree(child);
            }
        } while (FindNextFileA(h, &fd));
        (void)FindClose(h);
    }
    (void)SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    (void)RemoveDirectoryA(path);
#else
    DIR *d = opendir(path);
    if (d != NULL) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
                continue;
            }
            char child[MINDA_PATH_MAX];
            if (path_join(child, sizeof child, path, e->d_name)) {
                remove_tree(child);
            }
        }
        (void)closedir(d);
    }
    (void)chmod(path, 0700);
    (void)rmdir(path);
#endif
}

static int copy_file(const char *src, const char *dst)
{
    if (!ensure_parents(dst)) {
        return 0;
    }
    force_remove_file(dst);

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
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = 0;
            break;
        }
    }
    if (ferror(in)) {
        ok = 0;
    }
    (void)fclose(in);
    if (fclose(out) != 0) {
        ok = 0;
    }
    if (!ok) {
        force_remove_file(dst);
    }
    return ok;
}

static int copy_tree(const char *src, const char *dst)
{
    if (!path_is_dir(src)) {
        return copy_file(src, dst);
    }
    if (!ensure_dir(dst)) {
        return 0;
    }
#if defined(_WIN32)
    char pattern[MINDA_PATH_MAX];
    if (!path_join(pattern, sizeof pattern, src, "*")) {
        return 0;
    }
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }
    int ok = 1;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        char s[MINDA_PATH_MAX], d[MINDA_PATH_MAX];
        if (!path_join(s, sizeof s, src, fd.cFileName) ||
            !path_join(d, sizeof d, dst, fd.cFileName) || !copy_tree(s, d)) {
            ok = 0;
            break;
        }
    } while (FindNextFileA(h, &fd));
    (void)FindClose(h);
    return ok;
#else
    DIR *dir = opendir(src);
    if (dir == NULL) {
        return 0;
    }
    int ok = 1;
    struct dirent *e;
    while ((e = readdir(dir)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char s[MINDA_PATH_MAX], d[MINDA_PATH_MAX];
        if (!path_join(s, sizeof s, src, e->d_name) ||
            !path_join(d, sizeof d, dst, e->d_name) || !copy_tree(s, d)) {
            ok = 0;
            break;
        }
    }
    (void)closedir(dir);
    return ok;
#endif
}

/* Master the contents of tree_dir as a fresh ISO at iso_path. */
static minda_status_t master_tree(const char *tree_dir, const char *iso_path,
                                  const minda_eltorito_info_t *boot,
                                  minda_error_t *err)
{
    if (iso_init() < 0) {
        return minda_set_error(err, MINDA_E_INTERNAL, "isofs",
                               "cannot initialise libisofs");
    }
    IsoImage *image = NULL;
    if (iso_image_new("MINDAISO", &image) < 0 || image == NULL) {
        return minda_set_error(err, MINDA_E_INTERNAL, "isofs",
                               "cannot create ISO image");
    }
    IsoDir *root = iso_image_get_root(image);
    if (root == NULL || iso_tree_add_dir_rec(image, root, tree_dir) < 0) {
        iso_image_unref(image);
        return minda_set_error(err, MINDA_E_IO, "isofs",
                               "cannot add '%s' to the image", tree_dir);
    }
    minda_status_t bst = minda_eltorito_attach(image, boot, err);
    if (bst != MINDA_OK) {
        iso_image_unref(image);
        return bst;
    }

    IsoWriteOpts *opts = NULL;
    if (iso_write_opts_new(&opts, 0) < 0 || opts == NULL) {
        iso_image_unref(image);
        return minda_set_error(err, MINDA_E_NOMEM, "isofs",
                               "cannot allocate write options");
    }
    (void)iso_write_opts_set_rockridge(opts, 1);
    (void)iso_write_opts_set_joliet(opts, 1);

    struct burn_source *bs = NULL;
    if (iso_image_create_burn_source(image, opts, &bs) < 0 || bs == NULL) {
        iso_write_opts_free(opts);
        iso_image_unref(image);
        return minda_set_error(err, MINDA_E_INTERNAL, "isofs",
                               "cannot create burn source");
    }

    char tmp[MINDA_PATH_MAX];
    minda_status_t st = minda_temp_path("mindaiso-master", tmp, sizeof tmp);
    if (st != MINDA_OK) {
        local_burn_source_free(bs);
        iso_write_opts_free(opts);
        iso_image_unref(image);
        return minda_set_error(err, st, "isofs", "cannot create temp file");
    }

    FILE *out = fopen(tmp, "wb");
    if (out == NULL) {
        local_burn_source_free(bs);
        iso_write_opts_free(opts);
        iso_image_unref(image);
        return minda_set_error(err, MINDA_E_IO, "isofs",
                               "cannot open '%s'", tmp);
    }

    unsigned char buf[2048];
    int ok = 1;
    for (;;) {
        int n = burn_read(bs, buf, (int)sizeof buf);
        if (n < 0) {
            ok = 0;
            break;
        }
        if (n == 0) {
            break;
        }
        if (fwrite(buf, 1, (size_t)n, out) != (size_t)n) {
            ok = 0;
            break;
        }
    }
    if (fclose(out) != 0) {
        ok = 0;
    }
    local_burn_source_free(bs);
    iso_write_opts_free(opts);
    iso_image_unref(image);

    if (!ok) {
        force_remove_file(tmp);
        return minda_set_error(err, MINDA_E_IO, "isofs",
                               "cannot write the new image");
    }
    st = minda_replace_file(tmp, iso_path, err);
    if (st != MINDA_OK) {
        force_remove_file(tmp);
        return st;
    }
    return MINDA_OK;
}

static const char *effective_image_path(const char *image_path,
                                        const char *host_path, char *buf,
                                        size_t n)
{
    if (image_path != NULL && image_path[0] != '\0') {
        return image_path;
    }
    const char *base = host_path;
    for (const char *p = host_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    if (snprintf(buf, n, "/%s", base) <= 0) {
        return NULL;
    }
    return buf;
}

minda_status_t minda_isofs_add(const char *iso_path, const char *host_path,
                               const char *image_path,
                               const minda_edit_options_t *options,
                               minda_error_t *err)
{
    if (iso_path == NULL || host_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "isofs-add",
                               "image and host path are required");
    }
    if (!path_exists(host_path)) {
        return minda_set_error(err, MINDA_E_NOT_FOUND, "isofs-add",
                               "'%s' does not exist", host_path);
    }

    char auto_path[MINDA_PATH_MAX];
    const char *img = effective_image_path(image_path, host_path, auto_path,
                                           sizeof auto_path);
    char rel[MINDA_PATH_MAX];
    if (img == NULL || !normalize_image_path(img, rel, sizeof rel)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "isofs-add",
                               "invalid image path '%s'",
                               image_path != NULL ? image_path : "");
    }

    char tmpdir[MINDA_PATH_MAX];
    minda_status_t st = minda_temp_dir("mindaiso-edit", tmpdir, sizeof tmpdir);
    if (st != MINDA_OK) {
        return minda_set_error(err, st, "isofs-add",
                               "cannot create temporary directory");
    }

    minda_extract_options_t xo = minda_extract_options_default();
    xo.overwrite = 1;
    xo.preserve_mtime = 0;
    st = minda_archive_extract(iso_path, tmpdir, &xo, err);
    if (st != MINDA_OK) {
        remove_tree(tmpdir);
        return st;
    }

    minda_eltorito_info_t boot;
    st = minda_eltorito_read(iso_path, &boot, err);
    if (st != MINDA_OK) {
        remove_tree(tmpdir);
        return st;
    }
    st = minda_eltorito_prepare_tree(tmpdir, &boot, err);
    if (st != MINDA_OK) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return st;
    }

    char dest[MINDA_PATH_MAX];
    if (!path_join(dest, sizeof dest, tmpdir, rel)) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return minda_set_error(err, MINDA_E_LIMIT, "isofs-add",
                               "path too long");
    }

    int create_parents = (options != NULL) ? options->create_parents : 0;
    int overwrite = (options != NULL) ? options->overwrite_existing_entry : 0;

    char parent[MINDA_PATH_MAX];
    memcpy(parent, dest, strlen(dest) + 1);
    char *slash = strrchr(parent, '/');
    if (slash != NULL) {
        *slash = '\0';
    }
    if (!path_exists(parent)) {
        if (!create_parents || !ensure_parents(dest)) {
            minda_eltorito_cleanup(&boot);
            remove_tree(tmpdir);
            return minda_set_error(err, MINDA_E_NOT_FOUND, "isofs-add",
                                   "parent directory of '%s' does not exist",
                                   img);
        }
    }

    if (path_exists(dest)) {
        if (!overwrite) {
            minda_eltorito_cleanup(&boot);
            remove_tree(tmpdir);
            return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "isofs-add",
                                   "'%s' already exists", img);
        }
        remove_tree(dest);
    }

    if (!copy_tree(host_path, dest)) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return minda_set_error(err, MINDA_E_IO, "isofs-add",
                               "cannot copy '%s' into the image", host_path);
    }

    st = master_tree(tmpdir, iso_path, &boot, err);
    minda_eltorito_cleanup(&boot);
    remove_tree(tmpdir);
    return st;
}

minda_status_t minda_isofs_remove(const char *iso_path, const char *image_path,
                                  const minda_edit_options_t *options,
                                  minda_error_t *err)
{
    (void)options;
    if (iso_path == NULL || image_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "isofs-remove",
                               "image and entry path are required");
    }
    char rel[MINDA_PATH_MAX];
    if (!normalize_image_path(image_path, rel, sizeof rel)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "isofs-remove",
                               "invalid image path '%s'", image_path);
    }

    char tmpdir[MINDA_PATH_MAX];
    minda_status_t st = minda_temp_dir("mindaiso-edit", tmpdir, sizeof tmpdir);
    if (st != MINDA_OK) {
        return minda_set_error(err, st, "isofs-remove",
                               "cannot create temporary directory");
    }

    minda_extract_options_t xo = minda_extract_options_default();
    xo.overwrite = 1;
    xo.preserve_mtime = 0;
    st = minda_archive_extract(iso_path, tmpdir, &xo, err);
    if (st != MINDA_OK) {
        remove_tree(tmpdir);
        return st;
    }

    minda_eltorito_info_t boot;
    st = minda_eltorito_read(iso_path, &boot, err);
    if (st != MINDA_OK) {
        remove_tree(tmpdir);
        return st;
    }
    st = minda_eltorito_prepare_tree(tmpdir, &boot, err);
    if (st != MINDA_OK) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return st;
    }

    char dest[MINDA_PATH_MAX];
    if (!path_join(dest, sizeof dest, tmpdir, rel)) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return minda_set_error(err, MINDA_E_LIMIT, "isofs-remove",
                               "path too long");
    }
    if (!path_exists(dest)) {
        minda_eltorito_cleanup(&boot);
        remove_tree(tmpdir);
        return minda_set_error(err, MINDA_E_NOT_FOUND, "isofs-remove",
                               "'%s' does not exist in the image", image_path);
    }

    remove_tree(dest);
    st = master_tree(tmpdir, iso_path, &boot, err);
    minda_eltorito_cleanup(&boot);
    remove_tree(tmpdir);
    return st;
}
