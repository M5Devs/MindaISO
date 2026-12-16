/*
 * bincue.c - BIN/CUE -> ISO converter.
 *
 * Parses a CUE sheet (FILE/TRACK/INDEX), selects the requested data track and
 * streams its 2048-byte user data to a canonical ISO. Sector layouts 2048,
 * 2352 Mode 1/2 and 2336 Mode 2 are supported.
 *
 * Algorithm informed by bchunk (GPL-2.0-or-later), see third_party/ATTRIBUTION.md.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "convert_common.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define CUE_MAX_TRACKS 99
#define CUE_MAX_FILES  99

typedef struct {
    char name[1024];
} cue_file_t;

typedef struct {
    int      number;
    int      file_index;
    int      is_audio;
    uint32_t sector_size;
    minda_sector_layout_t layout;
    uint64_t index01_frame;
    int      has_index01;
} cue_track_t;

typedef struct {
    cue_file_t  files[CUE_MAX_FILES];
    int         file_count;
    cue_track_t tracks[CUE_MAX_TRACKS];
    int         track_count;
} cue_t;

static char *trim(char *s)
{
    while (*s != '\0' && isspace((unsigned char)*s)) {
        ++s;
    }
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) {
        s[--n] = '\0';
    }
    return s;
}

static int starts_with_ci(const char *s, const char *kw)
{
    while (*kw != '\0') {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*kw)) {
            return 0;
        }
        ++s;
        ++kw;
    }
    return 1;
}

static int mode_to_layout(const char *mode, uint32_t *size,
                          minda_sector_layout_t *layout, int *is_audio)
{
    *is_audio = 0;
    if (starts_with_ci(mode, "AUDIO")) {
        *is_audio = 1;
        return 1;
    }
    if (minda_ieq(mode, "MODE1/2048") || minda_ieq(mode, "MODE2/2048")) {
        *size = 2048;
        *layout = MINDA_SEC_2048;
        return 1;
    }
    if (minda_ieq(mode, "MODE1/2352")) {
        *size = 2352;
        *layout = MINDA_SEC_2352_MODE1;
        return 1;
    }
    if (minda_ieq(mode, "MODE2/2352")) {
        *size = 2352;
        *layout = MINDA_SEC_2352_MODE2;
        return 1;
    }
    if (minda_ieq(mode, "MODE2/2336")) {
        *size = 2336;
        *layout = MINDA_SEC_2336_MODE2;
        return 1;
    }
    return 0;
}

static void dirname_of(const char *path, char *out, size_t out_size)
{
    const char *slash = NULL;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            slash = p;
        }
    }
    if (slash == NULL) {
        if (out_size > 0) {
            out[0] = '\0';
        }
        return;
    }
    size_t n = (size_t)(slash - path);
    if (n >= out_size) {
        n = out_size - 1;
    }
    memcpy(out, path, n);
    out[n] = '\0';
}

static int join_path(char *out, size_t out_size, const char *dir,
                     const char *name)
{
    size_t nd = strlen(dir);
    size_t nn = strlen(name);
    size_t need = nd + (nd != 0 ? 1u : 0u) + nn + 1u;
    if (need > out_size) {
        return 0;
    }
    size_t pos = 0;
    if (nd != 0) {
        memcpy(out, dir, nd);
        pos = nd;
        out[pos++] = '/';
    }
    memcpy(out + pos, name, nn);
    out[pos + nn] = '\0';
    return 1;
}

static int parse_cue(const char *cue_path, cue_t *cue, minda_error_t *err)
{
    FILE *fp = fopen(cue_path, "r");
    if (fp == NULL) {
        return 0;
    }
    memset(cue, 0, sizeof *cue);
    char line[2048];
    int cur_track = -1;

    while (fgets(line, sizeof line, fp) != NULL) {
        char *s = trim(line);
        if (s[0] == '\0' || starts_with_ci(s, "REM") ||
            starts_with_ci(s, "CATALOG") || starts_with_ci(s, "TITLE") ||
            starts_with_ci(s, "PERFORMER") || starts_with_ci(s, "SONGWRITER") ||
            starts_with_ci(s, "PREGAP") || starts_with_ci(s, "POSTGAP")) {
            continue;
        }
        if (starts_with_ci(s, "FILE")) {
            char *q1 = strchr(s, '"');
            char *name = NULL;
            char *q2 = NULL;
            if (q1 != NULL) {
                q2 = strchr(q1 + 1, '"');
                if (q2 != NULL) {
                    *q2 = '\0';
                    name = q1 + 1;
                }
            }
            if (name == NULL) {
                /* Unquoted: FILE <name> <type> */
                char *sp = strchr(s, ' ');
                if (sp != NULL) {
                    name = trim(sp + 1);
                    char *sp2 = strrchr(name, ' ');
                    if (sp2 != NULL) {
                        *sp2 = '\0';
                    }
                }
            }
            if (name != NULL && cue->file_count < CUE_MAX_FILES) {
                (void)snprintf(cue->files[cue->file_count].name,
                               sizeof cue->files[0].name, "%s", name);
                ++cue->file_count;
            }
            cur_track = -1;
        } else if (starts_with_ci(s, "TRACK")) {
            int num = 0;
            char mode[64] = {0};
            if (sscanf(s, "%*s %d %63s", &num, mode) == 2 &&
                cue->track_count < CUE_MAX_TRACKS) {
                cue_track_t *t = &cue->tracks[cue->track_count];
                memset(t, 0, sizeof *t);
                t->number = num;
                t->file_index = cue->file_count > 0 ? cue->file_count - 1 : 0;
                if (!mode_to_layout(mode, &t->sector_size, &t->layout,
                                    &t->is_audio)) {
                    t->is_audio = 1; /* unknown mode: treat as non-data */
                }
                cur_track = cue->track_count;
                ++cue->track_count;
            }
        } else if (starts_with_ci(s, "INDEX") && cur_track >= 0) {
            int idx = 0;
            int m = 0;
            int sec = 0;
            int frame = 0;
            if (sscanf(s, "%*s %d %d:%d:%d", &idx, &m, &sec, &frame) == 4 &&
                idx == 1) {
                cue_track_t *t = &cue->tracks[cur_track];
                t->index01_frame =
                    (uint64_t)(((m * 60) + sec) * 75 + frame);
                t->has_index01 = 1;
            }
        }
    }
    (void)fclose(fp);
    (void)err;
    return cue->track_count > 0;
}

static const cue_track_t *select_track(const cue_t *cue, int wanted)
{
    if (wanted > 0) {
        for (int i = 0; i < cue->track_count; ++i) {
            if (cue->tracks[i].number == wanted && !cue->tracks[i].is_audio) {
                return &cue->tracks[i];
            }
        }
        return NULL;
    }
    for (int i = 0; i < cue->track_count; ++i) {
        if (!cue->tracks[i].is_audio) {
            return &cue->tracks[i];
        }
    }
    return NULL;
}

static minda_status_t bin_to_iso(const minda_handler_ctx_t *ctx, const char *dst,
                                 int overwrite, minda_error_t *err)
{
    const char *src = ctx->src_path;
    char cue_path[1024] = {0};
    char bin_path[1024] = {0};

    /* Decide which file is the cue sheet and which is the binary payload. */
    const char *ext = minda_path_extension(src);
    if (ctx->companion_path != NULL) {
        const char *cext = minda_path_extension(ctx->companion_path);
        if (cext != NULL && minda_ieq(cext, ".cue")) {
            (void)snprintf(cue_path, sizeof cue_path, "%s", ctx->companion_path);
            (void)snprintf(bin_path, sizeof bin_path, "%s", src);
        } else if (ext != NULL && minda_ieq(ext, ".cue")) {
            (void)snprintf(cue_path, sizeof cue_path, "%s", src);
            (void)snprintf(bin_path, sizeof bin_path, "%s",
                           ctx->companion_path);
        }
    } else if (ext != NULL && minda_ieq(ext, ".cue")) {
        (void)snprintf(cue_path, sizeof cue_path, "%s", src);
    } else if (ext != NULL && minda_ieq(ext, ".bin")) {
        char *derived = minda_with_extension(src, ".cue");
        if (derived != NULL) {
            (void)snprintf(cue_path, sizeof cue_path, "%s", derived);
            free(derived);
        }
        (void)snprintf(bin_path, sizeof bin_path, "%s", src);
    } else {
        (void)snprintf(bin_path, sizeof bin_path, "%s", src);
    }

    cue_t cue;
    int have_cue = (cue_path[0] != '\0') ? parse_cue(cue_path, &cue, err) : 0;
    if (cue_path[0] != '\0' && !have_cue) {
        return minda_set_error(err, MINDA_E_CORRUPT, "bincue",
                               "cannot parse CUE sheet '%s'", cue_path);
    }

    uint32_t sector_size = 0;
    minda_sector_layout_t layout = MINDA_SEC_2048;
    uint64_t start_byte = 0;
    uint64_t end_byte = 0;
    int track_count = 0;

    if (have_cue) {
        const cue_track_t *t = select_track(&cue, ctx->track_index);
        if (t == NULL) {
            return minda_set_error(err, MINDA_E_NOT_FOUND, "bincue",
                                   "no matching data track in '%s'", cue_path);
        }
        if (bin_path[0] == '\0') {
            /* Resolve the FILE entry relative to the cue sheet. */
            char dir[1024];
            dirname_of(cue_path, dir, sizeof dir);
            if (t->file_index < cue.file_count) {
                if (!join_path(bin_path, sizeof bin_path, dir,
                               cue.files[t->file_index].name)) {
                    return minda_set_error(err, MINDA_E_LIMIT, "bincue",
                                           "payload path too long");
                }
            }
        }
        sector_size = t->sector_size;
        layout = t->layout;
        start_byte = t->has_index01 ? t->index01_frame * sector_size : 0;
        track_count = cue.track_count;

        /* End at the next track that starts after this one. */
        uint64_t next_frame = 0;
        for (int i = 0; i < cue.track_count; ++i) {
            const cue_track_t *n = &cue.tracks[i];
            if (n->has_index01 && n->file_index == t->file_index &&
                n->index01_frame > t->index01_frame) {
                if (next_frame == 0 || n->index01_frame < next_frame) {
                    next_frame = n->index01_frame;
                }
            }
        }
        if (next_frame > 0) {
            end_byte = next_frame * sector_size;
        }
    } else {
        (void)snprintf(bin_path, sizeof bin_path, "%s", src);
    }

    FILE *in = fopen(bin_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "bincue",
                               "cannot open binary payload '%s'", bin_path);
    }
    uint64_t file_size = 0;
    if (minda_file_size(in, &file_size) != MINDA_OK) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_IO, "bincue",
                               "cannot size '%s'", bin_path);
    }
    if (sector_size == 0) {
        layout = minda_detect_sector_layout(in, &sector_size);
        start_byte = 0;
        track_count = 1;
    }
    if (end_byte == 0 || end_byte > file_size) {
        end_byte = file_size;
    }
    if (start_byte >= end_byte) {
        (void)fclose(in);
        return minda_set_error(err, MINDA_E_CORRUPT, "bincue",
                               "selected track is empty in '%s'", bin_path);
    }

    minda_out_t out;
    minda_status_t st = minda_out_open(&out, dst, overwrite, err);
    if (st != MINDA_OK) {
        (void)fclose(in);
        return st;
    }
    minda_progress_ctx_t prog;
    minda_progress_init(&prog, ctx->progress, ctx->progress_user,
                        MINDA_STAGE_CONVERT);
    st = minda_stream_range(in, start_byte, end_byte, sector_size, layout, &out,
                            &prog, err);
    (void)fclose(in);
    minda_status_t cst = minda_out_close(&out, st == MINDA_OK, err);
    (void)track_count;
    return (st != MINDA_OK) ? st : cst;
}

static minda_status_t bin_probe(const minda_handler_ctx_t *ctx,
                                minda_image_info_t *info, minda_error_t *err)
{
    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_BINCUE;
    FILE *in = fopen(ctx->src_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "bincue", "cannot open '%s'",
                               ctx->src_path);
    }
    uint32_t ss = 0;
    minda_sector_layout_t layout = minda_detect_sector_layout(in, &ss);
    info->sector_size = ss;
    info->track_count = 1;
    uint64_t size = 0;
    if (minda_file_size(in, &size) == MINDA_OK) {
        info->size_bytes = size;
        info->sector_count = ss != 0 ? size / ss : 0;
    }
    uint64_t iso_start = 0;
    if (minda_find_pvd(in, 0, size, ss, layout, &iso_start, NULL) == MINDA_OK) {
        info->is_bootable = 0;
    }
    (void)fclose(in);
    return MINDA_OK;
}

const minda_format_handler_t minda_handler_bincue = {
    MINDA_FORMAT_BINCUE,
    "bincue",
    bin_to_iso,
    bin_probe,
    NULL, NULL, NULL, NULL
};
