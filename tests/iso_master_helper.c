/*
 * Test-only ISO mastering helper.
 *
 * Compiled as C so it sees libburn's complete struct burn_source (the C++
 * headers only forward-declare it), then masters an ISO with libisofs.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <string.h>
#include <libburn/libburn.h>
#include <libisofs/libisofs.h>

#include <stdio.h>
#include <stdlib.h>

#if defined(_MSC_VER)
#  define MINDA_S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#else
#  define MINDA_S_ISDIR(m) S_ISDIR(m)
#endif

static const char *host_basename(const char *path)
{
    const char *base = path;
    for (; *path != '\0'; ++path) {
        if (*path == '/' || *path == '\\') {
            base = path + 1;
        }
    }
    return base;
}

int minda_test_master_iso(const char *iso_path, const char *const *host_paths,
                          int count);
int minda_test_master_bootable_iso(const char *iso_path,
                                   const char *const *host_paths, int count,
                                   const char *boot_path, int load_seg,
                                   int load_size);

static int master_common(const char *iso_path, const char *const *host_paths,
                         int count, const char *boot_path, int load_seg,
                         int load_size)
{
    if (iso_init() < 0) {
        return -8;
    }
    IsoImage *image = NULL;
    if (iso_image_new("mindaiso-test", &image) < 0 || image == NULL) {
        return -1;
    }
    IsoDir *root = iso_image_get_root(image);
    for (int i = 0; i < count; ++i) {
        struct stat st;
        if (stat(host_paths[i], &st) != 0) {
            iso_image_unref(image);
            return -2;
        }
        if (MINDA_S_ISDIR(st.st_mode)) {
            const char *base = host_basename(host_paths[i]);
            IsoDir *sub = NULL;
            if (iso_tree_add_new_dir(root, base, &sub) <= 0 || sub == NULL ||
                iso_tree_add_dir_rec(image, sub, host_paths[i]) <= 0) {
                iso_image_unref(image);
                return -2;
            }
        } else if (iso_tree_add_node(image, root, host_paths[i], NULL) <= 0) {
            iso_image_unref(image);
            return -2;
        }
    }

    if (boot_path != NULL) {
        ElToritoBootImage *boot = NULL;
        if (iso_image_set_boot_image(image, boot_path, ELTORITO_NO_EMUL,
                                     "/boot.catalog", &boot) < 0 ||
            boot == NULL) {
            iso_image_unref(image);
            return -9;
        }
        el_torito_set_boot_platform_id(boot, 0);
        el_torito_set_load_seg(boot, (short)load_seg);
        el_torito_set_load_size(boot, (short)load_size);
        (void)iso_image_set_boot_catalog_hidden(image, 1);
    }

    IsoWriteOpts *opts = NULL;
    if (iso_write_opts_new(&opts, 0) < 0 || opts == NULL) {
        iso_image_unref(image);
        return -3;
    }
    (void)iso_write_opts_set_rockridge(opts, 1);
    (void)iso_write_opts_set_joliet(opts, 1);

    struct burn_source *bs = NULL;
    if (iso_image_create_burn_source(image, opts, &bs) < 0 || bs == NULL) {
        iso_write_opts_free(opts);
        iso_image_unref(image);
        return -4;
    }
    FILE *out = fopen(iso_path, "wb");
    if (out == NULL) {
        if (--bs->refcount <= 0) {
            if (bs->free_data != NULL) {
                bs->free_data(bs);
            }
            free(bs);
        }
        iso_write_opts_free(opts);
        iso_image_unref(image);
        return -5;
    }

    unsigned char buf[2048];
    int rc = 0;
    for (;;) {
        int n = (bs->read != NULL) ? bs->read(bs, buf, (int)sizeof buf)
                                   : bs->read_xt(bs, buf, (int)sizeof buf);
        if (n < 0) {
            rc = -6;
            break;
        }
        if (n == 0) {
            break;
        }
        if (fwrite(buf, 1, (size_t)n, out) != (size_t)n) {
            rc = -7;
            break;
        }
    }
    (void)fclose(out);

    if (--bs->refcount <= 0) {
        if (bs->free_data != NULL) {
            bs->free_data(bs);
        }
        free(bs);
    }
    iso_write_opts_free(opts);
    iso_image_unref(image);
    return rc;
}

int minda_test_master_iso(const char *iso_path, const char *const *host_paths,
                          int count)
{
    return master_common(iso_path, host_paths, count, NULL, 0, 0);
}

int minda_test_master_bootable_iso(const char *iso_path,
                                   const char *const *host_paths, int count,
                                   const char *boot_path, int load_seg,
                                   int load_size)
{
    return master_common(iso_path, host_paths, count, boot_path, load_seg,
                         load_size);
}
