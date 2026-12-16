/*
 * eltorito.c - read, preserve and re-attach El Torito boot records.
 *
 * The system libisofs iso_image_import() is unusable here, so boot metadata
 * is parsed directly from the ISO (Boot Record Volume Descriptor at LBA 17
 * plus the boot catalog) before the extract/remaster cycle, then handed back
 * to libisofs via iso_image_set_boot_image()/iso_image_add_boot_image().
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "eltorito.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <unistd.h>
#endif

#define MINDA_PATH_MAX 4096
#define MINDA_BOOT_MAX_BYTES (64u * 1024u * 1024u)

static int path_join(char *out, size_t n, const char *a, const char *b)
{
    if (out == NULL || n == 0 || a == NULL || b == NULL) {
        return 0;
    }
    while (*b == '/' || *b == '\\') {
        ++b;
    }
    size_t len = strlen(a);
    int m = snprintf(out, n, "%s%s%s", a,
                     (len > 0 && (a[len - 1] == '/' || a[len - 1] == '\\'))
                         ? ""
                         : "/",
                     b);
    return m > 0 && (size_t)m < n;
}

static int file_exists(const char *path)
{
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

static void remove_file(const char *path)
{
#if defined(_WIN32)
    (void)SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    (void)DeleteFileA(path);
#else
    (void)chmod(path, 0600);
    (void)unlink(path);
#endif
}

static int copy_file(const char *src, const char *dst)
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
        remove_file(dst);
    }
    return ok;
}

static int files_equal(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb");
    if (fa == NULL) {
        return 0;
    }
    FILE *fb = fopen(b, "rb");
    if (fb == NULL) {
        (void)fclose(fa);
        return 0;
    }
    unsigned char ba[64 * 1024];
    unsigned char bb[64 * 1024];
    int equal = 1;
    for (;;) {
        size_t na = fread(ba, 1, sizeof ba, fa);
        size_t nb = fread(bb, 1, sizeof bb, fb);
        if (na != nb || memcmp(ba, bb, na) != 0) {
            equal = 0;
            break;
        }
        if (na == 0) {
            break;
        }
    }
    (void)fclose(fa);
    (void)fclose(fb);
    return equal;
}

/* ------------------------------------------------------------------ */
/* ISO 9660 directory walk: find a file by its extent LBA             */
/* ------------------------------------------------------------------ */
static void parse_rr_name(const unsigned char *rec, size_t rec_len,
                          size_t su_off, char *out, size_t out_n)
{
    size_t o = 0;
    if (out == NULL || out_n == 0) {
        return;
    }
    out[0] = '\0';
    while (su_off + 4 <= rec_len) {
        const unsigned char *e = rec + su_off;
        unsigned elen = e[2];
        if (elen < 4 || su_off + elen > rec_len) {
            break;
        }
        if (e[0] == 'N' && e[1] == 'M' && elen >= 5) {
            unsigned flags = e[4];
            if ((flags & 0x02u) == 0 && (flags & 0x04u) == 0) {
                for (unsigned i = 5; i < elen && o + 1 < out_n; ++i) {
                    out[o++] = (char)e[i];
                }
            }
            if ((flags & 0x01u) == 0) {
                break;
            }
        }
        su_off += elen;
    }
    out[o] = '\0';
}

static int walk_dir(FILE *fp, uint32_t extent, uint32_t size,
                    const char *prefix, uint32_t target, char *out_path,
                    size_t out_n, uint32_t *out_size, uint8_t *out_flags,
                    int depth)
{
    if (depth > 32 || size == 0 || size > 32u * 1024u * 1024u) {
        return 0;
    }
    unsigned char *data = (unsigned char *)malloc(size);
    if (data == NULL) {
        return 0;
    }
    if (minda_read_at(fp, (uint64_t)extent * 2048u, data, size) != MINDA_OK) {
        free(data);
        return 0;
    }

    int found = 0;
    size_t off = 0;
    while (off < size) {
        unsigned rec_len = data[off];
        if (rec_len == 0) {
            off = ((off / 2048u) + 1u) * 2048u;
            continue;
        }
        if (rec_len < 34 || off + rec_len > size) {
            break;
        }
        const unsigned char *rec = data + off;
        unsigned name_len = rec[32];
        if (33u + name_len > rec_len) {
            off += rec_len;
            continue;
        }
        const unsigned char *raw_name = rec + 33;
        if (name_len == 1 && (raw_name[0] == 0x00u || raw_name[0] == 0x01u)) {
            off += rec_len;
            continue;
        }

        uint32_t child_extent = minda_le32(rec + 2);
        uint32_t child_size = minda_le32(rec + 10);
        uint8_t flags = rec[25];

        char name[512];
        size_t su_off = 33u + name_len + ((name_len & 1u) ? 0u : 1u);
        parse_rr_name(rec, rec_len, su_off, name, sizeof name);
        if (name[0] == '\0') {
            size_t nl = name_len < sizeof(name) - 1 ? name_len : sizeof(name) - 1;
            memcpy(name, raw_name, nl);
            name[nl] = '\0';
            char *semi = strchr(name, ';');
            if (semi != NULL) {
                *semi = '\0';
            }
        }
        if (name[0] == '\0') {
            off += rec_len;
            continue;
        }

        char child[MINDA_PATH_MAX];
        int m;
        if (prefix[0] == '\0') {
            m = snprintf(child, sizeof child, "/%s", name);
        } else {
            m = snprintf(child, sizeof child, "%s/%s", prefix, name);
        }
        if (m <= 0 || (size_t)m >= sizeof child) {
            off += rec_len;
            continue;
        }

        if (child_extent == target) {
            if (out_path != NULL && out_n > 0) {
                memcpy(out_path, child, strlen(child) + 1);
            }
            if (out_size != NULL) {
                *out_size = child_size;
            }
            if (out_flags != NULL) {
                *out_flags = flags;
            }
            found = 1;
            break;
        }
        if ((flags & 0x02u) != 0 && depth < 32) {
            if (walk_dir(fp, child_extent, child_size, child, target, out_path,
                         out_n, out_size, out_flags, depth + 1)) {
                found = 1;
                break;
            }
        }
        off += rec_len;
    }
    free(data);
    return found;
}

static int iso_find_lba(FILE *fp, uint32_t target, char *out_path, size_t out_n,
                        uint32_t *out_size, uint8_t *out_flags)
{
    unsigned char pvd[2048];
    if (minda_read_at(fp, 16u * 2048u, pvd, sizeof pvd) != MINDA_OK) {
        return 0;
    }
    if (pvd[0] != 0x01u || memcmp(pvd + 1, "CD001", 5) != 0) {
        return 0;
    }
    uint32_t root_extent = minda_le32(pvd + 156 + 2);
    uint32_t root_size = minda_le32(pvd + 156 + 10);
    return walk_dir(fp, root_extent, root_size, "", target, out_path, out_n,
                    out_size, out_flags, 0);
}

/* ------------------------------------------------------------------ */
/* Boot Info Table / GRUB2 detection                                  */
/* ------------------------------------------------------------------ */
static int detect_boot_info(const char *path, uint32_t load_rba, uint64_t size,
                            int *has_bit, int *has_grub2)
{
    *has_bit = 0;
    *has_grub2 = 0;
    if (size < 64 || size > MINDA_BOOT_MAX_BYTES) {
        return 1;
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0;
    }
    unsigned char *buf = (unsigned char *)malloc((size_t)size);
    if (buf == NULL) {
        (void)fclose(fp);
        return 0;
    }
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        free(buf);
        (void)fclose(fp);
        return 0;
    }
    (void)fclose(fp);

    uint32_t checksum = 0;
    uint64_t off = 64;
    for (; off + 4 <= size; off += 4) {
        checksum += minda_le32(buf + off);
    }
    if (off < size) {
        uint32_t last = 0;
        for (uint64_t i = 0; i < size - off; ++i) {
            last |= (uint32_t)buf[off + i] << (8 * i);
        }
        checksum += last;
    }
    if (minda_le32(buf + 8) == 16u &&
        minda_le32(buf + 12) == load_rba &&
        minda_le32(buf + 16) == (uint32_t)size &&
        minda_le32(buf + 20) == checksum) {
        *has_bit = 1;
    }
    if (size >= 1020) {
        uint32_t expect = load_rba + 2u;
        if (minda_le32(buf + 1012) == expect &&
            minda_le32(buf + 1016) == 0u) {
            *has_grub2 = 1;
        }
    }
    free(buf);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Boot catalog parsing                                               */
/* ------------------------------------------------------------------ */
static uint64_t media_size(uint8_t media, uint16_t sector_count,
                           uint64_t resolved)
{
    switch (media) {
    case 1: return 1200u * 1024u;
    case 2: return 1440u * 1024u;
    case 3: return 2880u * 1024u;
    case 0:
        if (resolved > 0) {
            return resolved;
        }
        return (uint64_t)((sector_count != 0 ? sector_count : 4u) * 512u);
    case 4:
        if (resolved > 0) {
            return resolved;
        }
        return (uint64_t)sector_count * 512u;
    default: return 0;
    }
}

static int save_boot_image(FILE *iso, const minda_eltorito_image_t *img,
                           const char *dst)
{
    FILE *out = fopen(dst, "wb");
    if (out == NULL) {
        return 0;
    }
    unsigned char buf[64 * 1024];
    uint64_t left = img->byte_size;
    uint64_t pos = (uint64_t)img->load_rba * 2048u;
    int ok = 1;
    while (left > 0) {
        size_t chunk = (left > sizeof buf) ? sizeof buf : (size_t)left;
        if (minda_read_at(iso, pos, buf, chunk) != MINDA_OK ||
            fwrite(buf, 1, chunk, out) != chunk) {
            ok = 0;
            break;
        }
        pos += chunk;
        left -= chunk;
    }
    if (fclose(out) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove_file(dst);
    }
    return ok;
}

minda_status_t minda_eltorito_read(const char *iso_path,
                                   minda_eltorito_info_t *out,
                                   minda_error_t *err)
{
    if (iso_path == NULL || out == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "eltorito",
                               "missing ISO path or output");
    }
    memset(out, 0, sizeof *out);
    FILE *fp = fopen(iso_path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "eltorito",
                               "cannot open '%s'", iso_path);
    }

    unsigned char brvd[2048];
    if (minda_read_at(fp, 17u * 2048u, brvd, sizeof brvd) != MINDA_OK ||
        brvd[0] != 0x00u || memcmp(brvd + 1, "CD001", 5) != 0 ||
        memcmp(brvd + 7, "EL TORITO SPECIFICATION", 23) != 0) {
        (void)fclose(fp);
        return MINDA_OK; /* not bootable */
    }

    out->catalog_lba = minda_le32(brvd + 71);
    uint32_t cat_size = 0;
    uint8_t cat_flags = 0;
    (void)iso_find_lba(fp, out->catalog_lba, out->catalog_path,
                       sizeof out->catalog_path, &cat_size, &cat_flags);

    unsigned char cat[2048];
    if (out->catalog_lba == 0 ||
        minda_read_at(fp, (uint64_t)out->catalog_lba * 2048u, cat,
                      sizeof cat) != MINDA_OK ||
        cat[0] != 0x01u || cat[30] != 0x55u || cat[31] != 0xAAu) {
        (void)fclose(fp);
        return minda_set_error(err, MINDA_E_CORRUPT, "eltorito",
                               "'%s' has an invalid El Torito catalog",
                               iso_path);
    }

    uint8_t platform_id = cat[1];
    uint8_t id_string[28];
    memset(id_string, 0, sizeof id_string);
    memcpy(id_string, cat + 4, 24);

    size_t off = 32;
    while (off + 32 <= sizeof cat) {
        uint8_t type = cat[off];
        if (type == 0x00u) {
            break;
        }
        if (type == 0x90u || type == 0x91u) {
            platform_id = cat[off + 1];
            memset(id_string, 0, sizeof id_string);
            memcpy(id_string, cat + off + 4, 28);
            off += 32;
            continue;
        }
        if (out->count >= MINDA_ELTORITO_MAX_IMAGES) {
            break;
        }
        minda_eltorito_image_t *img = &out->images[out->count];
        memset(img, 0, sizeof *img);
        img->platform_id = platform_id;
        img->media_type = (uint8_t)(cat[off + 1] & 0x0Fu);
        img->load_seg = (uint16_t)(cat[off + 2] | (cat[off + 3] << 8));
        img->sector_count = (uint16_t)(cat[off + 6] | (cat[off + 7] << 8));
        img->load_rba = minda_le32(cat + off + 8);
        img->bootable = (type == 0x88u);
        memcpy(img->id_string, id_string, sizeof img->id_string);
        memcpy(img->selection_crit, cat + off + 12, 20);

        uint32_t resolved = 0;
        uint8_t flags = 0;
        (void)iso_find_lba(fp, img->load_rba, img->tree_path,
                           sizeof img->tree_path, &resolved, &flags);
        img->byte_size = media_size(img->media_type, img->sector_count,
                                    resolved);
        if (img->byte_size == 0 || img->byte_size > MINDA_BOOT_MAX_BYTES) {
            (void)fclose(fp);
            minda_eltorito_cleanup(out);
            return minda_set_error(err, MINDA_E_CORRUPT, "eltorito",
                                   "boot image %d has an unsupported size",
                                   out->count);
        }

        minda_status_t st = minda_temp_path("mindaiso-boot", img->saved_path,
                                            sizeof img->saved_path);
        if (st != MINDA_OK ||
            !save_boot_image(fp, img, img->saved_path)) {
            (void)fclose(fp);
            minda_eltorito_cleanup(out);
            return minda_set_error(err, MINDA_E_IO, "eltorito",
                                   "cannot save boot image %d", out->count);
        }
        (void)detect_boot_info(img->saved_path, img->load_rba, img->byte_size,
                               &img->boot_info_table, &img->grub2_boot_info);
        ++out->count;
        off += 32;
    }

    (void)fclose(fp);
    out->present = (out->count > 0);
    return MINDA_OK;
}

/* ------------------------------------------------------------------ */
/* Tree preparation and libisofs re-attachment                        */
/* ------------------------------------------------------------------ */
static int find_content_rec(const char *root, const char *rel,
                            const char *saved, uint64_t size, char *out,
                            size_t out_n, int depth)
{
    if (depth > 32) {
        return 0;
    }
    char dir[MINDA_PATH_MAX];
    if (rel[0] == '\0') {
        if (strlen(root) + 1 > sizeof dir) {
            return 0;
        }
        memcpy(dir, root, strlen(root) + 1);
    } else if (!path_join(dir, sizeof dir, root, rel)) {
        return 0;
    }

#if defined(_WIN32)
    char pattern[MINDA_PATH_MAX];
    if (!path_join(pattern, sizeof pattern, dir, "*")) {
        return 0;
    }
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        char child_rel[MINDA_PATH_MAX];
        if (rel[0] == '\0') {
            snprintf(child_rel, sizeof child_rel, "%s", fd.cFileName);
        } else {
            snprintf(child_rel, sizeof child_rel, "%s/%s", rel, fd.cFileName);
        }
        char full[MINDA_PATH_MAX];
        if (!path_join(full, sizeof full, root, child_rel)) {
            continue;
        }
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if (find_content_rec(root, child_rel, saved, size, out, out_n,
                                 depth + 1)) {
                (void)FindClose(h);
                return 1;
            }
        } else if ((uint64_t)fd.nFileSizeHigh * 0x100000000ull +
                       fd.nFileSizeLow == size &&
                   files_equal(full, saved)) {
            if (out_n > 0) {
                memcpy(out, child_rel, strlen(child_rel) + 1);
            }
            (void)FindClose(h);
            return 1;
        }
    } while (FindNextFileA(h, &fd));
    (void)FindClose(h);
#else
    DIR *d = opendir(dir);
    if (d == NULL) {
        return 0;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char child_rel[MINDA_PATH_MAX];
        if (rel[0] == '\0') {
            snprintf(child_rel, sizeof child_rel, "%s", e->d_name);
        } else {
            snprintf(child_rel, sizeof child_rel, "%s/%s", rel, e->d_name);
        }
        char full[MINDA_PATH_MAX];
        if (!path_join(full, sizeof full, root, child_rel)) {
            continue;
        }
        struct stat st;
        if (stat(full, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            if (find_content_rec(root, child_rel, saved, size, out, out_n,
                                 depth + 1)) {
                (void)closedir(d);
                return 1;
            }
        } else if (S_ISREG(st.st_mode) && (uint64_t)st.st_size == size &&
                   files_equal(full, saved)) {
            if (out_n > 0) {
                memcpy(out, child_rel, strlen(child_rel) + 1);
            }
            (void)closedir(d);
            return 1;
        }
    }
    (void)closedir(d);
#endif
    return 0;
}

minda_status_t minda_eltorito_prepare_tree(const char *tree_dir,
                                           minda_eltorito_info_t *info,
                                           minda_error_t *err)
{
    if (tree_dir == NULL || info == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "eltorito",
                               "missing tree directory");
    }
    if (!info->present) {
        return MINDA_OK;
    }

    char stale[MINDA_PATH_MAX];
    if (info->catalog_path[0] != '\0' &&
        path_join(stale, sizeof stale, tree_dir, info->catalog_path) &&
        file_exists(stale)) {
        remove_file(stale);
    }
    if (path_join(stale, sizeof stale, tree_dir, "/.mindaiso_boot.catalog") &&
        file_exists(stale)) {
        remove_file(stale);
    }

    for (int i = 0; i < info->count; ++i) {
        minda_eltorito_image_t *img = &info->images[i];
        char full[MINDA_PATH_MAX];
        int have = 0;
        if (img->tree_path[0] != '\0' &&
            path_join(full, sizeof full, tree_dir, img->tree_path) &&
            file_exists(full)) {
            have = 1;
        }
        if (!have) {
            char rel[MINDA_PATH_MAX];
            if (find_content_rec(tree_dir, "", img->saved_path, img->byte_size,
                                 rel, sizeof rel, 0)) {
                if (snprintf(img->tree_path, sizeof img->tree_path, "/%s", rel) <= 0) {
                    return minda_set_error(err, MINDA_E_LIMIT, "eltorito",
                                           "boot image path too long");
                }
                have = 1;
            }
        }
        if (!have) {
            char rel[128];
            snprintf(rel, sizeof rel, "/.mindaiso-boot-%d.img", i);
            if (!path_join(full, sizeof full, tree_dir, rel) ||
                !copy_file(img->saved_path, full)) {
                return minda_set_error(err, MINDA_E_IO, "eltorito",
                                       "cannot stage boot image %d", i);
            }
            memcpy(img->tree_path, rel, strlen(rel) + 1);
        }
    }
    return MINDA_OK;
}

minda_status_t minda_eltorito_attach(IsoImage *image,
                                     const minda_eltorito_info_t *info,
                                     minda_error_t *err)
{
    if (image == NULL || info == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "eltorito",
                               "missing image or boot info");
    }
    if (!info->present || info->count == 0) {
        return MINDA_OK;
    }

    static const char catalog_path[] = "/.mindaiso_boot.catalog";
    for (int i = 0; i < info->count; ++i) {
        const minda_eltorito_image_t *img = &info->images[i];
        enum eltorito_boot_media_type type;
        switch (img->media_type) {
        case 0: type = ELTORITO_NO_EMUL; break;
        case 1:
        case 2:
        case 3: type = ELTORITO_FLOPPY_EMUL; break;
        case 4: type = ELTORITO_HARD_DISC_EMUL; break;
        default:
            return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE,
                                   "eltorito",
                                   "unsupported boot media type %u",
                                   (unsigned)img->media_type);
        }

        ElToritoBootImage *boot = NULL;
        int r;
        if (i == 0) {
            r = iso_image_set_boot_image(image, img->tree_path, type,
                                         catalog_path, &boot);
        } else {
            r = iso_image_add_boot_image(image, img->tree_path, type, 0, &boot);
        }
        if (r < 0 || boot == NULL) {
            return minda_set_error(err, MINDA_E_INTERNAL, "eltorito",
                                   "cannot attach boot image %d", i);
        }
        (void)el_torito_set_boot_platform_id(boot, img->platform_id);
        el_torito_set_load_seg(boot, (short)img->load_seg);
        el_torito_set_load_size(boot, (short)img->sector_count);
        uint8_t id_string[28];
        uint8_t selection_crit[20];
        memcpy(id_string, img->id_string, sizeof id_string);
        memcpy(selection_crit, img->selection_crit, sizeof selection_crit);
        (void)el_torito_set_id_string(boot, id_string);
        (void)el_torito_set_selection_crit(boot, selection_crit);
        if (!img->bootable) {
            el_torito_set_no_bootable(boot);
        }
        int opts = (img->boot_info_table ? 0x01 : 0) |
                   (img->grub2_boot_info ? 0x200 : 0);
        if (opts != 0 && el_torito_set_isolinux_options(boot, opts, 0) < 0) {
            return minda_set_error(err, MINDA_E_INTERNAL, "eltorito",
                                   "cannot set boot options for image %d", i);
        }
    }
    (void)iso_image_set_boot_catalog_hidden(image, 1);
    return MINDA_OK;
}

void minda_eltorito_cleanup(minda_eltorito_info_t *info)
{
    if (info == NULL) {
        return;
    }
    for (int i = 0; i < info->count; ++i) {
        if (info->images[i].saved_path[0] != '\0') {
            remove_file(info->images[i].saved_path);
            info->images[i].saved_path[0] = '\0';
        }
    }
    memset(info, 0, sizeof *info);
}
