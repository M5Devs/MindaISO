/*
 * eltorito.h - El Torito boot record preservation for the libisofs editor.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef MINDA_ELTORITO_H
#define MINDA_ELTORITO_H

#include "minda_internal.h"

#include <libisofs/libisofs.h>

#define MINDA_ELTORITO_MAX_IMAGES 32

typedef struct minda_eltorito_image {
    uint8_t  platform_id;
    uint8_t  media_type;      /* 0=no emul, 1=1.2M, 2=1.44M, 3=2.88M, 4=hdd */
    uint16_t load_seg;
    uint16_t sector_count;
    uint32_t load_rba;
    uint8_t  id_string[28];
    uint8_t  selection_crit[20];
    int      bootable;
    int      boot_info_table;
    int      grub2_boot_info;
    uint64_t byte_size;
    char     saved_path[1024]; /* temp file holding the boot image bytes   */
    char     tree_path[1024];  /* path inside the extracted tree ("/x/y") */
} minda_eltorito_image_t;

typedef struct minda_eltorito_info {
    int      present;
    uint32_t catalog_lba;
    char     catalog_path[1024];
    int      count;
    minda_eltorito_image_t images[MINDA_ELTORITO_MAX_IMAGES];
} minda_eltorito_info_t;

/* Parse the Boot Record Volume Descriptor and catalog; save each boot image
 * to a temporary file. Returns MINDA_OK with present=0 for non-bootable ISOs. */
minda_status_t minda_eltorito_read(const char *iso_path,
                                   minda_eltorito_info_t *out,
                                   minda_error_t *err);

/* Locate each boot image in the extracted tree (by path or content) and
 * copy it in under a generated name if it was hidden. */
minda_status_t minda_eltorito_prepare_tree(const char *tree_dir,
                                           minda_eltorito_info_t *info,
                                           minda_error_t *err);

/* Re-attach the saved boot images to a freshly mastered libisofs image. */
minda_status_t minda_eltorito_attach(IsoImage *image,
                                     const minda_eltorito_info_t *info,
                                     minda_error_t *err);

/* Remove temporary boot-image files. */
void minda_eltorito_cleanup(minda_eltorito_info_t *info);

#endif /* MINDA_ELTORITO_H */
