/*
 * mindaiso.h - Public C API for libmindaiso
 *
 * MindaISO is a cross-platform disc image Swiss Army knife.
 * libmindaiso is the reusable engine: format detection, conversion,
 * listing, extraction and (later) in-place ISO editing.
 *
 * Design contract (enforced by the architecture rules):
 *   - Pure C11 ABI, callable from C and C++ (extern "C").
 *   - NO exit(), NO stdout/stderr printing, NO global mutable state.
 *   - Every fallible entry point returns a minda_status_t and accepts an
 *     optional minda_error_t* out-parameter for human-readable detail.
 *   - Long-running operations accept an optional progress callback that may
 *     request cancellation by returning non-zero.
 *   - Thread-safe: distinct handles may be used concurrently from different
 *     threads. A single handle must not be shared across threads without
 *     external synchronization.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 The MindaISO Authors
 */
#ifndef MINDAISO_H
#define MINDAISO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Version                                                            */
/* ------------------------------------------------------------------ */
#define MINDAISO_VERSION_MAJOR 0
#define MINDAISO_VERSION_MINOR 1
#define MINDAISO_VERSION_PATCH 1
#define MINDAISO_VERSION_STRING "0.1.1"

/* ABI version for the shared library. Bumped on breaking ABI changes. */
#define MINDAISO_ABI_VERSION 1u

/* ------------------------------------------------------------------ */
/* Export / calling-convention macros                                 */
/* ------------------------------------------------------------------ */
#if defined(_WIN32) && defined(MINDAISO_SHARED)
#  if defined(MINDAISO_BUILDING_LIBRARY)
#    define MINDAISO_API __declspec(dllexport)
#  else
#    define MINDAISO_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define MINDAISO_API __attribute__((visibility("default")))
#else
#  define MINDAISO_API
#endif

/* Returns the library version string, e.g. "0.1.0". Never NULL. */
MINDAISO_API const char *minda_version_string(void);
MINDAISO_API uint32_t     minda_abi_version(void);

/* ------------------------------------------------------------------ */
/* Status codes                                                       */
/* ------------------------------------------------------------------ */
/*
 * MINDA_OK (0) is success. Every other value is a failure. Codes are stable
 * and may be compared with ==. They are intentionally distinct from errno so
 * that callers do not depend on platform errno values.
 */
typedef enum minda_status {
    MINDA_OK = 0,

    MINDA_E_INVALID_ARG = 1,   /* NULL/out-of-range argument                */
    MINDA_E_IO,                /* open/read/write/seek failure              */
    MINDA_E_NOMEM,             /* allocation failure                        */
    MINDA_E_UNRECOGNIZED_FORMAT, /* magic bytes match no known format       */
    MINDA_E_UNSUPPORTED_FORMAT,  /* recognised but not implemented yet      */
    MINDA_E_CORRUPT,           /* structurally invalid / truncated image    */
    MINDA_E_UNSUPPORTED_FEATURE, /* valid input needs an unimplemented path */
    MINDA_E_NOT_FOUND,         /* source or entry does not exist            */
    MINDA_E_ALREADY_EXISTS,    /* destination exists, overwrite disabled    */
    MINDA_E_CANCELLED,         /* progress callback requested cancel        */
    MINDA_E_READ_ONLY,         /* attempted mutation of read-only medium    */
    MINDA_E_PERMISSION,        /* filesystem permission denied              */
    MINDA_E_LIMIT,             /* a documented resource limit was hit        */
    MINDA_E_STATE,             /* call invalid for the handle's current state */
    MINDA_E_NOT_IMPLEMENTED,   /* feature planned for a later phase         */
    MINDA_E_INTERNAL            /* invariant violation (a bug)               */
} minda_status_t;

/* Stable, human-readable, never-NULL name for a status code. */
MINDAISO_API const char *minda_status_string(minda_status_t status);

/* 1 if the status represents an error, 0 if it is MINDA_OK. */
MINDAISO_API int minda_status_is_error(minda_status_t status);

/* ------------------------------------------------------------------ */
/* Error detail                                                       */
/* ------------------------------------------------------------------ */
/*
 * Optional per-call error detail. Pass NULL if you only need the return code.
 * Zero-initialise before use; the library overwrites all fields on failure
 * and leaves them untouched on success.
 */
#define MINDA_ERROR_MESSAGE_MAX 256
#define MINDA_ERROR_CONTEXT_MAX 128

typedef struct minda_error {
    minda_status_t code;
    char message[MINDA_ERROR_MESSAGE_MAX]; /* human-readable description     */
    char context[MINDA_ERROR_CONTEXT_MAX]; /* e.g. "opening 'disc.iso'"      */
} minda_error_t;

/* Zeroes an error struct. Safe with NULL. */
MINDAISO_API void minda_error_clear(minda_error_t *err);

/* ------------------------------------------------------------------ */
/* Formats                                                            */
/* ------------------------------------------------------------------ */
typedef enum minda_format {
    MINDA_FORMAT_UNKNOWN = 0,
    MINDA_FORMAT_ISO,        /* ISO 9660 (+ Joliet/Rock Ridge/El Torito)   */
    MINDA_FORMAT_BINCUE,     /* raw BIN tracks + .cue sheet                */
    MINDA_FORMAT_DAA,        /* PowerISO Direct-Access-Archive             */
    MINDA_FORMAT_UIF,        /* MagicISO Universal Image Format            */
    MINDA_FORMAT_NRG,        /* Nero Burning ROM image                     */
    MINDA_FORMAT_MDF,        /* Alcohol 120% Media Descriptor (.mdf/.mds)  */
    MINDA_FORMAT_CDI,        /* DiscJuggler image                          */
    MINDA_FORMAT_CDRDAO,     /* .toc/.bin (cdrdao) - reserved              */
    MINDA_FORMAT_FLOPPY,     /* FAT12/FAT16 floppy image (.img/.ima/.vfd)  */
    MINDA_FORMAT_COUNT
} minda_format_t;

/* Stable, never-NULL name ("iso", "bincue", ...) and the reverse. */
MINDAISO_API const char *minda_format_name(minda_format_t format);
MINDAISO_API minda_format_t minda_format_from_name(const char *name);

/* Capability bit flags reported per format. */
typedef enum minda_format_cap {
    MINDA_CAP_NONE      = 0u,
    MINDA_CAP_READ      = 1u << 0, /* can open and read metadata/contents   */
    MINDA_CAP_CONVERT   = 1u << 1, /* can be converted to ISO               */
    MINDA_CAP_EXTRACT   = 1u << 2, /* can extract files directly            */
    MINDA_CAP_WRITE     = 1u << 3, /* can be created/authored               */
    MINDA_CAP_EDIT      = 1u << 4  /* supports add_file/remove_file         */
} minda_format_cap_t;

MINDAISO_API uint32_t minda_format_capabilities(minda_format_t format);

/* ------------------------------------------------------------------ */
/* Progress reporting                                                 */
/* ------------------------------------------------------------------ */
typedef enum minda_progress_stage {
    MINDA_STAGE_DETECT = 0,
    MINDA_STAGE_OPEN,
    MINDA_STAGE_PARSE,
    MINDA_STAGE_CONVERT,
    MINDA_STAGE_EXTRACT,
    MINDA_STAGE_WRITE,
    MINDA_STAGE_VERIFY,
    MINDA_STAGE_DONE
} minda_progress_stage_t;

typedef struct minda_progress {
    minda_progress_stage_t stage;
    uint64_t processed;      /* bytes or items completed so far             */
    uint64_t total;          /* expected total, or 0 if unknown             */
    const char *message;     /* optional short status, may be NULL          */
} minda_progress_t;

/*
 * Progress callback. Return 0 to continue, non-zero to cancel. Cancellation
 * surfaces as MINDA_E_CANCELLED from the originating call.
 */
typedef int (*minda_progress_fn)(const minda_progress_t *progress, void *user);

/* Convenience: stage name, never NULL. */
MINDAISO_API const char *minda_progress_stage_name(minda_progress_stage_t stage);

/* ------------------------------------------------------------------ */
/* Detection                                                          */
/* ------------------------------------------------------------------ */
/*
 * Sniff a format from magic bytes (and, where needed, sibling files such as
 * a .cue/.mds companion). `minda_detect_format` is strict: it returns
 * MINDA_E_UNRECOGNIZED_FORMAT when nothing matches. `..._lenient` always
 * returns MINDA_OK and sets *out_format to MINDA_FORMAT_UNKNOWN instead.
 */
MINDAISO_API minda_status_t minda_detect_format(const char *path,
                                                minda_format_t *out_format,
                                                minda_error_t *err);

/* Never fails on unknown: sets UNKNOWN and returns MINDA_OK. */
MINDAISO_API minda_status_t minda_detect_format_lenient(const char *path,
                                                        minda_format_t *out_format,
                                                        minda_error_t *err);

/* Detection purely from a memory buffer (first bytes of an image). */
MINDAISO_API minda_status_t minda_detect_format_from_memory(const void *data,
                                                            size_t len,
                                                            minda_format_t *out_format);

/* ------------------------------------------------------------------ */
/* Image handle (metadata + streaming access)                         */
/* ------------------------------------------------------------------ */
typedef struct minda_image minda_image_t;

typedef struct minda_open_options {
    /* When non-NULL, overrides auto-detection (e.g. raw BIN needs its CUE). */
    const char *companion_path;   /* .cue / .mds / .ccd, or NULL             */
    minda_format_t forced_format; /* MINDA_FORMAT_UNKNOWN = auto             */
    minda_progress_fn progress;
    void *progress_user;
} minda_open_options_t;

typedef struct minda_image_info {
    minda_format_t format;
    uint64_t       size_bytes;      /* total image size on disk               */
    uint64_t       sector_count;    /* 2048/2352-byte sectors, 0 if N/A       */
    uint32_t       sector_size;     /* 2048 (ISO) or 2352 (raw), 0 if N/A     */
    uint32_t       track_count;     /* 0 if not a multi-track image           */
    char           volume_label[64];
    char           system_id[32];
    char           application_id[128];
    uint8_t        is_bootable;     /* El Torito / bootable track             */
    uint8_t        is_multisession;
} minda_image_info_t;

MINDAISO_API minda_status_t minda_image_open(const char *path,
                                             const minda_open_options_t *options,
                                             minda_image_t **out_image,
                                             minda_error_t *err);

MINDAISO_API minda_status_t minda_image_get_info(const minda_image_t *image,
                                                 minda_image_info_t *out_info,
                                                 minda_error_t *err);

MINDAISO_API minda_status_t minda_image_close(minda_image_t *image);

/* ------------------------------------------------------------------ */
/* Listing                                                            */
/* ------------------------------------------------------------------ */
typedef struct minda_entry {
    char     path[512];       /* '/'-separated path inside the image       */
    uint64_t size;            /* file size in bytes (0 for directories)    */
    int64_t  mtime_unix;      /* modification time, 0 if unknown           */
    uint32_t flags;           /* minda_entry_flag_t bit flags              */
} minda_entry_t;

typedef enum minda_entry_flag {
    MINDA_ENTRY_DIR       = 1u << 0,
    MINDA_ENTRY_SYMLINK   = 1u << 1,
    MINDA_ENTRY_HIDDEN    = 1u << 2,
    MINDA_ENTRY_BOOT      = 1u << 3,
    MINDA_ENTRY_EXECUTABLE= 1u << 4
} minda_entry_flag_t;

/*
 * Called once per entry. Return MINDA_OK to continue, or an error/cancel to
 * stop iteration (the callback's non-OK value is propagated).
 */
typedef minda_status_t (*minda_entry_fn)(const minda_entry_t *entry, void *user);

typedef struct minda_list_options {
    int recursive;            /* descend into subdirectories (default 1)   */
    int include_hidden;       /* include hidden/system entries (default 0) */
    const char *subtree;      /* limit to this image path, or NULL = root  */
} minda_list_options_t;

/* List the contents of an already-open image. */
MINDAISO_API minda_status_t minda_image_list(const minda_image_t *image,
                                             const minda_list_options_t *options,
                                             minda_entry_fn callback,
                                             void *user,
                                             minda_error_t *err);

/*
 * Convenience: open `path`, list it, close it. Works for any readable format;
 * non-ISO containers are normalised internally.
 */
MINDAISO_API minda_status_t minda_list_contents(const char *path,
                                                const minda_list_options_t *options,
                                                minda_entry_fn callback,
                                                void *user,
                                                minda_error_t *err);

/* ------------------------------------------------------------------ */
/* Conversion                                                         */
/* ------------------------------------------------------------------ */
typedef struct minda_convert_options {
    const char *companion_path; /* .cue/.mds/.ccd for raw containers, or NULL */
    int track_index;            /* 0 = auto (first data track), 1..N = track  */
    int verify_after_write;     /* re-read and sanity-check the output        */
    int overwrite;              /* replace dst if it exists (default 0)       */
    minda_progress_fn progress;
    void *progress_user;
} minda_convert_options_t;

/*
 * Convert any supported image to a canonical ISO 9660 image at `dst_path`.
 *
 * Pipeline: detect -> open -> normalise (DAA/UIF/NRG/MDF/BIN+CUE -> raw 2048)
 * -> write ISO -> optional verify. Output is a standard ISO 9660 image that
 * the rest of the API (and any OS) can read.
 */
MINDAISO_API minda_status_t minda_convert_to_iso(const char *src_path,
                                                 const char *dst_path,
                                                 const minda_convert_options_t *options,
                                                 minda_error_t *err);

/* ------------------------------------------------------------------ */
/* Extraction                                                         */
/* ------------------------------------------------------------------ */
typedef struct minda_extract_options {
    const char *companion_path; /* as above, or NULL                          */
    int track_index;            /* 0 = auto (first data track)                */
    int overwrite;              /* replace existing files (default 0)         */
    int preserve_mtime;         /* restore recorded timestamps (default 1)    */
    const char *path_filter;    /* only extract entries under this path, NULL=all */
    minda_progress_fn progress;
    void *progress_user;
} minda_extract_options_t;

/*
 * Extract the filesystem of any supported image into `dest_dir`.
 * Any container (ISO, BIN/CUE, DAA, UIF, NRG, MDF, CDI) is accepted: non-ISO
 * formats are normalised to a temporary ISO internally, then walked via
 * libarchive, so callers never have to convert manually first.
 */
MINDAISO_API minda_status_t minda_extract_image(const char *src_path,
                                                const char *dest_dir,
                                                const minda_extract_options_t *options,
                                                minda_error_t *err);

/* ------------------------------------------------------------------ */
/* Editing (ISO in-place authoring; libisofs-backed)                  */
/* ------------------------------------------------------------------ */
typedef struct minda_edit_options {
    int overwrite_existing_entry; /* replace an existing entry with same path */
    int create_parents;           /* create missing parent directories        */
    minda_progress_fn progress;
    void *progress_user;
} minda_edit_options_t;

/*
 * Add a host file or directory tree into the ISO at `image_path`.
 * `image_path` is the destination path inside the image (e.g. "/docs/a.txt").
 */
MINDAISO_API minda_status_t minda_add_file(const char *iso_path,
                                           const char *host_path,
                                           const char *image_path,
                                           const minda_edit_options_t *options,
                                           minda_error_t *err);

/* Remove an entry (file or directory tree) at `image_path` from the ISO. */
MINDAISO_API minda_status_t minda_remove_file(const char *iso_path,
                                              const char *image_path,
                                              const minda_edit_options_t *options,
                                              minda_error_t *err);


/* ------------------------------------------------------------------ */
/* Floppy images (FAT12/FAT16)                                        */
/* ------------------------------------------------------------------ */
#define MINDA_BOOT_SECTOR_SIZE 512

typedef enum minda_floppy_size {
    MINDA_FLOPPY_360K = 0,
    MINDA_FLOPPY_720K,
    MINDA_FLOPPY_1200K,
    MINDA_FLOPPY_1440K,
    MINDA_FLOPPY_2880K
} minda_floppy_size_t;

typedef struct minda_create_floppy_options {
    minda_floppy_size_t size;       /* default: 1.44M                         */
    int fat_bits;                   /* 0 = auto, 12 or 16                     */
    const char *volume_label;       /* <= 11 chars, NULL for none             */
    const char *oem_name;           /* <= 8 chars, NULL for default           */
    int overwrite;                  /* replace an existing image (default 0)  */
    minda_progress_fn progress;
    void *progress_user;
} minda_create_floppy_options_t;

typedef struct minda_boot_sector_options {
    int preserve_bpb;               /* copy bytes 3..61 from the old sector   */
} minda_boot_sector_options_t;

/* Create and format a blank FAT12/FAT16 floppy image. */
MINDAISO_API minda_status_t minda_create_floppy(
    const char *path, const minda_create_floppy_options_t *options,
    minda_error_t *err);

/* Read/inject the raw 512-byte boot sector. */
MINDAISO_API minda_status_t minda_read_boot_sector(
    const char *path, unsigned char out[MINDA_BOOT_SECTOR_SIZE],
    minda_error_t *err);
MINDAISO_API minda_status_t minda_write_boot_sector(
    const char *path, const unsigned char sector[MINDA_BOOT_SECTOR_SIZE],
    const minda_boot_sector_options_t *options, minda_error_t *err);

/* ------------------------------------------------------------------ */
/* Option defaults (declared last: all option structs are defined)     */
/* ------------------------------------------------------------------ */
/*
 * Every *_options_t may be zero-initialised (`minda_convert_options_t o = {0};`)
 * and used as-is: 0 means "false" for flags and "auto" for track selection.
 * These helpers return a struct pre-filled with the recommended defaults
 * (e.g. recursive listing, preserve timestamps).
 */
MINDAISO_API minda_open_options_t    minda_open_options_default(void);
MINDAISO_API minda_list_options_t    minda_list_options_default(void);
MINDAISO_API minda_convert_options_t minda_convert_options_default(void);
MINDAISO_API minda_extract_options_t minda_extract_options_default(void);
MINDAISO_API minda_edit_options_t    minda_edit_options_default(void);
MINDAISO_API minda_create_floppy_options_t minda_create_floppy_options_default(void);
MINDAISO_API minda_boot_sector_options_t   minda_boot_sector_options_default(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* MINDAISO_H */
