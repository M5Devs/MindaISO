/*
 * mindaiso_api.c - public API dispatch: image handles, listing, conversion,
 * extraction and editing. All format-specific work is delegated to the
 * handler registry; all filesystem walking to libarchive.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <stdlib.h>
#include <string.h>

struct minda_image {
    char              path[1024];
    char              companion[1024];
    minda_format_t    format;
    minda_image_info_t info;
};

/* ------------------------------------------------------------------ */
/* Option defaults                                                    */
/* ------------------------------------------------------------------ */
minda_open_options_t minda_open_options_default(void)
{
    minda_open_options_t o;
    memset(&o, 0, sizeof o);
    o.forced_format = MINDA_FORMAT_UNKNOWN;
    return o;
}

minda_list_options_t minda_list_options_default(void)
{
    minda_list_options_t o;
    memset(&o, 0, sizeof o);
    o.recursive = 1;
    o.include_hidden = 0;
    return o;
}

minda_convert_options_t minda_convert_options_default(void)
{
    minda_convert_options_t o;
    memset(&o, 0, sizeof o);
    o.track_index = 0;
    o.overwrite = 0;
    return o;
}

minda_extract_options_t minda_extract_options_default(void)
{
    minda_extract_options_t o;
    memset(&o, 0, sizeof o);
    o.track_index = 0;
    o.preserve_mtime = 1;
    return o;
}

minda_edit_options_t minda_edit_options_default(void)
{
    minda_edit_options_t o;
    memset(&o, 0, sizeof o);
    o.create_parents = 1;
    return o;
}

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */
static minda_status_t detect_for(const char *path, minda_format_t forced,
                                 minda_format_t *out, minda_error_t *err)
{
    if (forced != MINDA_FORMAT_UNKNOWN) {
        *out = forced;
        return MINDA_OK;
    }
    return minda_detect_format_lenient(path, out, err);
}

static void fill_size(const char *path, minda_image_info_t *info)
{
    if (info->size_bytes != 0) {
        return;
    }
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        uint64_t size = 0;
        if (minda_file_size(fp, &size) == MINDA_OK) {
            info->size_bytes = size;
        }
        (void)fclose(fp);
    }
}

static minda_status_t normalize_to_temp(const char *src, minda_format_t fmt,
                                        const char *companion, int track_index,
                                        minda_progress_fn progress,
                                        void *user, char *tmp, size_t tmp_size,
                                        minda_error_t *err)
{
    if (fmt == MINDA_FORMAT_ISO) {
        if (strlen(src) + 1 > tmp_size) {
            return minda_set_error(err, MINDA_E_LIMIT, "normalize",
                                   "source path too long");
        }
        memcpy(tmp, src, strlen(src) + 1);
        return MINDA_OK;
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h == NULL || h->to_iso == NULL) {
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FORMAT, "normalize",
                               "no handler can convert '%s' (%s) to ISO; "
                               "was the library built with MINDA_ENABLE_GPL=ON?",
                               src, minda_format_name(fmt));
    }
    minda_status_t st = minda_temp_path("mindaiso-norm", tmp, tmp_size);
    if (st != MINDA_OK) {
        return minda_set_error(err, st, "normalize",
                               "cannot create temporary ISO");
    }
    minda_handler_ctx_t ctx;
    ctx.src_path = src;
    ctx.companion_path = companion;
    ctx.track_index = track_index;
    ctx.progress = progress;
    ctx.progress_user = user;

    st = h->to_iso(&ctx, tmp, 1, err);
    if (st != MINDA_OK) {
        (void)remove(tmp);
        tmp[0] = '\0';
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Image handle                                                       */
/* ------------------------------------------------------------------ */
minda_status_t minda_image_open(const char *path,
                                const minda_open_options_t *options,
                                minda_image_t **out_image, minda_error_t *err)
{
    if (path == NULL || out_image == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "image_open",
                               "path and out_image must be non-NULL");
    }
    *out_image = NULL;
    if (strlen(path) >= sizeof(((minda_image_t *)0)->path)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "image_open",
                               "path too long");
    }

    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_format_t forced = (options != NULL) ? options->forced_format
                                              : MINDA_FORMAT_UNKNOWN;
    minda_status_t st = detect_for(path, forced, &fmt, err);
    if (st != MINDA_OK) {
        return st;
    }
    if (fmt == MINDA_FORMAT_UNKNOWN) {
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT, "image_open",
                               "unrecognised disc image '%s'", path);
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h == NULL) {
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FORMAT, "image_open",
                               "format '%s' is not enabled in this build",
                               minda_format_name(fmt));
    }

    minda_image_t *img = (minda_image_t *)calloc(1, sizeof *img);
    if (img == NULL) {
        return minda_set_error(err, MINDA_E_NOMEM, "image_open", "out of memory");
    }
    memcpy(img->path, path, strlen(path) + 1);
    if (options != NULL && options->companion_path != NULL &&
        strlen(options->companion_path) < sizeof img->companion) {
        memcpy(img->companion, options->companion_path,
               strlen(options->companion_path) + 1);
    }
    img->format = fmt;

    minda_handler_ctx_t ctx;
    ctx.src_path = img->path;
    ctx.companion_path = img->companion[0] != '\0' ? img->companion : NULL;
    ctx.track_index = 0;
    ctx.progress = (options != NULL) ? options->progress : NULL;
    ctx.progress_user = (options != NULL) ? options->progress_user : NULL;

    if (fmt == MINDA_FORMAT_ISO) {
        st = minda_iso_probe(img->path, &img->info, err);
    } else if (h->probe != NULL) {
        st = h->probe(&ctx, &img->info, err);
        if (st == MINDA_E_NOT_IMPLEMENTED) {
            memset(&img->info, 0, sizeof img->info);
            img->info.format = fmt;
            st = MINDA_OK;
        }
    } else {
        memset(&img->info, 0, sizeof img->info);
        img->info.format = fmt;
    }
    if (st != MINDA_OK) {
        free(img);
        return st;
    }
    img->info.format = fmt;
    fill_size(img->path, &img->info);
    *out_image = img;
    return MINDA_OK;
}

minda_status_t minda_image_get_info(const minda_image_t *image,
                                    minda_image_info_t *out_info,
                                    minda_error_t *err)
{
    if (image == NULL || out_info == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "image_info",
                               "image and out_info must be non-NULL");
    }
    *out_info = image->info;
    return MINDA_OK;
}

minda_status_t minda_image_close(minda_image_t *image)
{
    free(image);
    return MINDA_OK;
}

minda_status_t minda_image_list(const minda_image_t *image,
                                const minda_list_options_t *options,
                                minda_entry_fn callback, void *user,
                                minda_error_t *err)
{
    if (image == NULL || callback == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "image_list",
                               "image and callback must be non-NULL");
    }
    const minda_format_handler_t *h = minda_handler_for(image->format);
    if (h != NULL && h->list != NULL) {
        minda_handler_ctx_t ctx;
        ctx.src_path = image->path;
        ctx.companion_path = image->companion[0] != '\0' ? image->companion : NULL;
        ctx.track_index = 0;
        ctx.progress = NULL;
        ctx.progress_user = NULL;
        return h->list(&ctx, options, callback, user, err);
    }
    if (image->format == MINDA_FORMAT_ISO) {
        return minda_archive_list(image->path, options, callback, user, err);
    }
    char tmp[1024];
    minda_status_t st = normalize_to_temp(image->path, image->format,
                                          image->companion[0] != '\0'
                                              ? image->companion
                                              : NULL,
                                          0, NULL, NULL, tmp, sizeof tmp, err);
    if (st != MINDA_OK) {
        return st;
    }
    st = minda_archive_list(tmp, options, callback, user, err);
    (void)remove(tmp);
    return st;
}

minda_status_t minda_list_contents(const char *path,
                                   const minda_list_options_t *options,
                                   minda_entry_fn callback, void *user,
                                   minda_error_t *err)
{
    if (path == NULL || callback == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "list_contents",
                               "path and callback must be non-NULL");
    }
    minda_image_t *img = NULL;
    minda_status_t st = minda_image_open(path, NULL, &img, err);
    if (st != MINDA_OK) {
        return st;
    }
    st = minda_image_list(img, options, callback, user, err);
    (void)minda_image_close(img);
    return st;
}

/* ------------------------------------------------------------------ */
/* Conversion                                                         */
/* ------------------------------------------------------------------ */
minda_status_t minda_convert_to_iso(const char *src_path, const char *dst_path,
                                    const minda_convert_options_t *options,
                                    minda_error_t *err)
{
    if (src_path == NULL || dst_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "convert_to_iso",
                               "src_path and dst_path must be non-NULL");
    }
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_status_t st = minda_detect_format_lenient(src_path, &fmt, err);
    if (st != MINDA_OK) {
        return st;
    }
    if (fmt == MINDA_FORMAT_UNKNOWN) {
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT,
                               "convert_to_iso", "unrecognised image '%s'",
                               src_path);
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h == NULL || h->to_iso == NULL) {
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FORMAT,
                               "convert_to_iso",
                               "no converter for '%s' (%s)",
                               src_path, minda_format_name(fmt));
    }
    minda_handler_ctx_t ctx;
    ctx.src_path = src_path;
    ctx.companion_path = (options != NULL) ? options->companion_path : NULL;
    ctx.track_index = (options != NULL) ? options->track_index : 0;
    ctx.progress = (options != NULL) ? options->progress : NULL;
    ctx.progress_user = (options != NULL) ? options->progress_user : NULL;
    int overwrite = (options != NULL) ? options->overwrite : 0;
    return h->to_iso(&ctx, dst_path, overwrite, err);
}

/* ------------------------------------------------------------------ */
/* Extraction                                                         */
/* ------------------------------------------------------------------ */
minda_status_t minda_extract_image(const char *src_path, const char *dest_dir,
                                   const minda_extract_options_t *options,
                                   minda_error_t *err)
{
    if (src_path == NULL || dest_dir == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "extract_image",
                               "src_path and dest_dir are required");
    }
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_status_t st = minda_detect_format_lenient(src_path, &fmt, err);
    if (st != MINDA_OK) {
        return st;
    }
    if (fmt == MINDA_FORMAT_UNKNOWN) {
        return minda_set_error(err, MINDA_E_UNRECOGNIZED_FORMAT,
                               "extract_image", "unrecognised image '%s'",
                               src_path);
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h != NULL && h->extract != NULL) {
        minda_handler_ctx_t ctx;
        ctx.src_path = src_path;
        ctx.companion_path = (options != NULL) ? options->companion_path : NULL;
        ctx.track_index = (options != NULL) ? options->track_index : 0;
        ctx.progress = (options != NULL) ? options->progress : NULL;
        ctx.progress_user = (options != NULL) ? options->progress_user : NULL;
        return h->extract(&ctx, dest_dir, options, err);
    }
    if (fmt == MINDA_FORMAT_ISO) {
        return minda_archive_extract(src_path, dest_dir, options, err);
    }
    char tmp[1024];
    st = normalize_to_temp(src_path, fmt,
                           (options != NULL) ? options->companion_path : NULL,
                           (options != NULL) ? options->track_index : 0,
                           (options != NULL) ? options->progress : NULL,
                           (options != NULL) ? options->progress_user : NULL,
                           tmp, sizeof tmp, err);
    if (st != MINDA_OK) {
        return st;
    }
    st = minda_archive_extract(tmp, dest_dir, options, err);
    (void)remove(tmp);
    return st;
}

/* ------------------------------------------------------------------ */
/* Editing                                                            */
/* ------------------------------------------------------------------ */
minda_status_t minda_add_file(const char *iso_path, const char *host_path,
                              const char *image_path,
                              const minda_edit_options_t *options,
                              minda_error_t *err)
{
    if (iso_path == NULL || host_path == NULL || image_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "add_file",
                               "iso_path, host_path and image_path are required");
    }
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_status_t st = minda_detect_format_lenient(iso_path, &fmt, err);
    if (st != MINDA_OK) {
        return st;
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h != NULL && h->add != NULL) {
        return h->add(iso_path, host_path, image_path, options, err);
    }
#ifdef MINDA_ENABLE_GPL
    if (fmt == MINDA_FORMAT_ISO) {
        return minda_isofs_add(iso_path, host_path, image_path, options, err);
    }
#endif
    (void)options;
    return minda_set_error(err, MINDA_E_UNSUPPORTED_FORMAT, "add_file",
                           "cannot edit '%s' (%s)", iso_path,
                           minda_format_name(fmt));
}

minda_status_t minda_remove_file(const char *iso_path, const char *image_path,
                                 const minda_edit_options_t *options,
                                 minda_error_t *err)
{
    if (iso_path == NULL || image_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "remove_file",
                               "iso_path and image_path are required");
    }
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_status_t st = minda_detect_format_lenient(iso_path, &fmt, err);
    if (st != MINDA_OK) {
        return st;
    }
    const minda_format_handler_t *h = minda_handler_for(fmt);
    if (h != NULL && h->remove != NULL) {
        return h->remove(iso_path, image_path, options, err);
    }
#ifdef MINDA_ENABLE_GPL
    if (fmt == MINDA_FORMAT_ISO) {
        return minda_isofs_remove(iso_path, image_path, options, err);
    }
#endif
    (void)options;
    return minda_set_error(err, MINDA_E_UNSUPPORTED_FORMAT, "remove_file",
                           "cannot edit '%s' (%s)", iso_path,
                           minda_format_name(fmt));
}
