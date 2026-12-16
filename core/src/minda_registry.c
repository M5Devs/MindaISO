/*
 * minda_registry.c - the internal, compile-time format-handler registry.
 *
 * The table is immutable (const) so there is no global mutable state. GPL
 * handlers are only referenced when MINDA_ENABLE_GPL is defined, which keeps
 * the core library cleanly separable under LGPL-3.0-or-later.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#include <stdlib.h>
#include <string.h>

extern const minda_format_handler_t minda_handler_iso;
extern const minda_format_handler_t minda_handler_floppy;

#ifdef MINDA_ENABLE_GPL
extern const minda_format_handler_t minda_handler_bincue;
extern const minda_format_handler_t minda_handler_nrg;
extern const minda_format_handler_t minda_handler_mdf;
extern const minda_format_handler_t minda_handler_cdi;
extern const minda_format_handler_t minda_handler_daa;
extern const minda_format_handler_t minda_handler_uif;
#endif

static const minda_format_handler_t *const g_handlers[] = {
    &minda_handler_iso,
    &minda_handler_floppy,
#ifdef MINDA_ENABLE_GPL
    &minda_handler_bincue,
    &minda_handler_nrg,
    &minda_handler_mdf,
    &minda_handler_cdi,
    &minda_handler_daa,
    &minda_handler_uif,
#endif
    NULL
};

const minda_format_handler_t *minda_handler_for(minda_format_t format)
{
    for (size_t i = 0; g_handlers[i] != NULL; ++i) {
        if (g_handlers[i]->format == format) {
            return g_handlers[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* ISO handler (core): "conversion" is a verified byte copy.          */
/* ------------------------------------------------------------------ */
static minda_status_t iso_copy_to_iso(const minda_handler_ctx_t *ctx,
                                      const char *dst, int overwrite,
                                      minda_error_t *err)
{
    if (ctx == NULL || ctx->src_path == NULL || dst == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "iso-copy",
                               "missing source or destination");
    }
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "iso-copy",
                               "cannot open '%s'", ctx->src_path);
    }
    uint64_t size = 0;
    if (minda_file_size(in, &size) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "iso-copy",
                               "cannot size '%s'", ctx->src_path);
    }

    minda_out_t out;
    minda_status_t st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }

    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_WRITE);

    unsigned char buf[64 * 1024];
    uint64_t done = 0;
    st = MINDA_OK;
    for (;;) {
        size_t n = fread(buf, 1, sizeof buf, in);
        if (n == 0) {
            break;
        }
        st = minda_out_write(&out, buf, n, err);
        if (st != MINDA_OK) {
            break;
        }
        done += (uint64_t)n;
        if (minda_progress_report(&prog, done, size, NULL)) {
            st = minda_set_error(err, MINDA_E_CANCELLED, "iso-copy",
                                 "cancelled by progress callback");
            break;
        }
    }
    if (st == MINDA_OK && done != size) {
        st = minda_set_error(err, MINDA_E_CORRUPT, "iso-copy",
                             "short copy (%llu of %llu bytes)",
                             (unsigned long long)done,
                             (unsigned long long)size);
    }
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    return (st != MINDA_OK) ? st : cst;
}

const minda_format_handler_t minda_handler_iso = {
    MINDA_FORMAT_ISO,
    "iso",
    iso_copy_to_iso,
    NULL, /* probe uses minda_iso_probe directly from the API layer */
    NULL, NULL, NULL, NULL
};
