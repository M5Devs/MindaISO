/*
 * floppy.c - FAT12/FAT16 floppy image support (LGPL core).
 *
 * Backed by ChaN's FatFs (vendored in core/src/floppy/fatfs, R0.15). FatFs
 * runs directly against the raw image through a small diskio shim, so no OS
 * mount or root privileges are needed. FatFs is not reentrant and keeps a
 * small static volume table, so every operation is serialised by a mutex and
 * the active image is published through a thread-local context.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "minda_internal.h"

#define DIR FF_DIR
#include "fatfs/ff.h"
#undef DIR
#include "fatfs/diskio.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#  define MINDA_MKDIR(p) _mkdir(p)
#  define MINDA_FSEEK64(fp, off, whence) _fseeki64((fp), (off), (whence))
#else
#  include <dirent.h>
#  include <pthread.h>
#  include <unistd.h>
#  define MINDA_MKDIR(p) mkdir((p), 0777)
#  define MINDA_FSEEK64(fp, off, whence) fseeko((fp), (off), (whence))
#endif

#define MINDA_FLOPPY_PATH 1024
#define MINDA_FAT_PATH    512

#if defined(_MSC_VER)
#  define MINDA_S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#else
#  define MINDA_S_ISDIR(m) S_ISDIR(m)
#endif

/* ------------------------------------------------------------------ */
/* Disk I/O shim                                                      */
/* ------------------------------------------------------------------ */
typedef struct {
    FILE    *fp;
    uint64_t size;
    int      writable;
} minda_floppy_ctx_t;

typedef struct {
    FATFS             fs;
    minda_floppy_ctx_t ctx;
} minda_floppy_mount_t;

#if defined(_MSC_VER)
#  define MINDA_TLS __declspec(thread)
#else
#  define MINDA_TLS _Thread_local
#endif

static MINDA_TLS minda_floppy_ctx_t g_floppy_ctx_storage;
static MINDA_TLS minda_floppy_ctx_t *g_floppy_ctx;

#if defined(_WIN32)
static SRWLOCK g_floppy_lock = SRWLOCK_INIT;
static void floppy_lock(void) { AcquireSRWLockExclusive(&g_floppy_lock); }
static void floppy_unlock(void) { ReleaseSRWLockExclusive(&g_floppy_lock); }
#else
static pthread_mutex_t g_floppy_lock = PTHREAD_MUTEX_INITIALIZER;
static void floppy_lock(void) { (void)pthread_mutex_lock(&g_floppy_lock); }
static void floppy_unlock(void) { (void)pthread_mutex_unlock(&g_floppy_lock); }
#endif

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv != 0 || g_floppy_ctx == NULL || g_floppy_ctx->fp == NULL) {
        return STA_NOINIT;
    }
    return 0;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (disk_status(pdrv) != 0 || buff == NULL) {
        return RES_NOTRDY;
    }
    uint64_t off = (uint64_t)sector * 512u;
    uint64_t len = (uint64_t)count * 512u;
    if (off + len > g_floppy_ctx->size) {
        return RES_PARERR;
    }
    if (MINDA_FSEEK64(g_floppy_ctx->fp, (long long)off, SEEK_SET) != 0) {
        return RES_ERROR;
    }
    if (fread(buff, 1, (size_t)len, g_floppy_ctx->fp) != (size_t)len) {
        return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (disk_status(pdrv) != 0 || buff == NULL || !g_floppy_ctx->writable) {
        return RES_WRPRT;
    }
    uint64_t off = (uint64_t)sector * 512u;
    uint64_t len = (uint64_t)count * 512u;
    if (off + len > g_floppy_ctx->size) {
        return RES_PARERR;
    }
    if (MINDA_FSEEK64(g_floppy_ctx->fp, (long long)off, SEEK_SET) != 0) {
        return RES_ERROR;
    }
    if (fwrite(buff, 1, (size_t)len, g_floppy_ctx->fp) != (size_t)len) {
        return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (disk_status(pdrv) != 0) {
        return RES_NOTRDY;
    }
    switch (cmd) {
    case CTRL_SYNC:
        return (fflush(g_floppy_ctx->fp) == 0) ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(LBA_t *)buff = (LBA_t)(g_floppy_ctx->size / 512u);
        return RES_OK;
    case GET_SECTOR_SIZE:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(WORD *)buff = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(DWORD *)buff = 1;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

/* ------------------------------------------------------------------ */
/* Mount helpers                                                      */
/* ------------------------------------------------------------------ */
static minda_status_t floppy_open_raw(const char *path, int writable,
                                      minda_floppy_mount_t *m,
                                      minda_error_t *err)
{
    memset(m, 0, sizeof *m);
    m->ctx.fp = fopen(path, writable ? "r+b" : "rb");
    if (m->ctx.fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot open '%s'", path);
    }
    if (minda_file_size(m->ctx.fp, &m->ctx.size) != MINDA_OK) {
        (void)fclose(m->ctx.fp);
        m->ctx.fp = NULL;
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot size '%s'", path);
    }
    m->ctx.writable = writable;
    floppy_lock();
    g_floppy_ctx_storage = m->ctx;
    g_floppy_ctx = &g_floppy_ctx_storage;
    return MINDA_OK;
}

static void floppy_close_raw(minda_floppy_mount_t *m)
{
    g_floppy_ctx = NULL;
    floppy_unlock();
    if (m->ctx.fp != NULL) {
        (void)fclose(m->ctx.fp);
    }
    memset(m, 0, sizeof *m);
}

static minda_status_t map_fr(FRESULT fr, minda_error_t *err, const char *what)
{
    switch (fr) {
    case FR_OK:
        return MINDA_OK;
    case FR_NO_FILE:
    case FR_NO_PATH:
        return minda_set_error(err, MINDA_E_NOT_FOUND, "floppy", "%s", what);
    case FR_EXIST:
        return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy", "%s",
                               what);
    case FR_NO_FILESYSTEM:
        return minda_set_error(err, MINDA_E_CORRUPT, "floppy",
                               "not a FAT filesystem");
    case FR_WRITE_PROTECTED:
        return minda_set_error(err, MINDA_E_READ_ONLY, "floppy", "%s", what);
    case FR_DENIED:
        return minda_set_error(err, MINDA_E_PERMISSION, "floppy", "%s", what);
    case FR_NOT_ENOUGH_CORE:
        return minda_set_error(err, MINDA_E_NOMEM, "floppy", "%s", what);
    case FR_INVALID_NAME:
    case FR_INVALID_OBJECT:
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy", "%s", what);
    default:
        return minda_set_error(err, MINDA_E_IO, "floppy", "%s", what);
    }
}

static minda_status_t floppy_mount(const char *path, int writable,
                                   minda_floppy_mount_t *m, minda_error_t *err)
{
    minda_status_t st = floppy_open_raw(path, writable, m, err);
    if (st != MINDA_OK) {
        return st;
    }
    FRESULT fr = f_mount(&m->fs, "", 1);
    if (fr != FR_OK) {
        floppy_close_raw(m);
        return map_fr(fr, err, "cannot mount image");
    }
    return MINDA_OK;
}

static void floppy_unmount(minda_floppy_mount_t *m)
{
    (void)f_mount(NULL, "", 0);
    floppy_close_raw(m);
}

/* ------------------------------------------------------------------ */
/* BPB / format detection                                             */
/* ------------------------------------------------------------------ */
typedef struct {
    uint16_t bytes_per_sector;
    uint8_t  sectors_per_cluster;
    uint16_t reserved_sectors;
    uint8_t  num_fats;
    uint16_t root_entries;
    uint32_t total_sectors;
    uint8_t  media;
    uint16_t fat_size16;
    uint32_t fat_size32;
    int      fat_bits;
    char     oem[9];
    char     label[12];
    char     fs_type[9];
} minda_floppy_bpb_t;

static uint16_t rd16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void trim_copy(char *dst, size_t dst_n, const unsigned char *src,
                      size_t src_n)
{
    while (src_n > 0 && src[src_n - 1] == ' ') {
        --src_n;
    }
    if (src_n >= dst_n) {
        src_n = dst_n - 1;
    }
    memcpy(dst, src, src_n);
    dst[src_n] = '\0';
}

static int parse_bpb(const unsigned char *s, uint64_t file_size,
                     minda_floppy_bpb_t *b)
{
    if (s[510] != 0x55u || s[511] != 0xAAu) {
        return 0;
    }
    if (s[0] != 0xEBu && s[0] != 0xE9u) {
        return 0;
    }
    memset(b, 0, sizeof *b);
    b->bytes_per_sector = rd16(s + 11);
    b->sectors_per_cluster = s[13];
    b->reserved_sectors = rd16(s + 14);
    b->num_fats = s[16];
    b->root_entries = rd16(s + 17);
    uint16_t total16 = rd16(s + 19);
    uint32_t total32 = rd32(s + 32);
    b->total_sectors = (total16 != 0) ? total16 : total32;
    b->media = s[21];
    b->fat_size16 = rd16(s + 22);
    b->fat_size32 = rd32(s + 36);

    if (b->bytes_per_sector != 512 || b->sectors_per_cluster == 0 ||
        (b->sectors_per_cluster & (b->sectors_per_cluster - 1)) != 0 ||
        b->reserved_sectors == 0 || (b->num_fats != 1 && b->num_fats != 2) ||
        b->root_entries == 0 || b->total_sectors == 0 ||
        !(b->media == 0xF0u || b->media >= 0xF8u) ||
        (b->fat_size16 == 0 && b->fat_size32 == 0)) {
        return 0;
    }
    uint64_t total_bytes = (uint64_t)b->total_sectors * b->bytes_per_sector;
    if (total_bytes > file_size) {
        return 0;
    }

    uint32_t fat_sectors = (uint32_t)b->num_fats *
                           (b->fat_size16 != 0 ? b->fat_size16 : b->fat_size32);
    uint32_t root_sectors =
        ((uint32_t)b->root_entries * 32u + b->bytes_per_sector - 1u) /
        b->bytes_per_sector;
    uint32_t overhead = b->reserved_sectors + fat_sectors + root_sectors;
    if (overhead >= b->total_sectors) {
        return 0;
    }
    uint32_t data_sectors = b->total_sectors - overhead;
    uint32_t clusters = data_sectors / b->sectors_per_cluster;
    b->fat_bits = (clusters < 4085u) ? 12 : (clusters < 65525u ? 16 : 32);

    trim_copy(b->oem, sizeof b->oem, s + 3, 8);
    trim_copy(b->label, sizeof b->label, s + 43, 11);
    trim_copy(b->fs_type, sizeof b->fs_type, s + 54, 8);
    return 1;
}

static int known_floppy_size(uint64_t size)
{
    switch (size) {
    case 163840:  /* 160K */
    case 184320:  /* 180K */
    case 327680:  /* 320K */
    case 368640:  /* 360K */
    case 737280:  /* 720K */
    case 1228800: /* 1.2M */
    case 1474560: /* 1.44M */
    case 2949120: /* 2.88M */
        return 1;
    default:
        return 0;
    }
}

int minda_floppy_detect(FILE *fp, uint64_t size)
{
    if (fp == NULL || !known_floppy_size(size)) {
        return 0;
    }
    unsigned char boot[512];
    if (minda_read_at(fp, 0, boot, sizeof boot) != MINDA_OK) {
        return 0;
    }
    minda_floppy_bpb_t bpb;
    return parse_bpb(boot, size, &bpb);
}

int minda_floppy_detect_memory(const void *data, size_t len)
{
    if (data == NULL || len < 512 || !known_floppy_size((uint64_t)len)) {
        return 0;
    }
    minda_floppy_bpb_t bpb;
    return parse_bpb((const unsigned char *)data, len, &bpb);
}

/* ------------------------------------------------------------------ */
/* Path helpers                                                       */
/* ------------------------------------------------------------------ */
static int normalize_rel(const char *in, char *out, size_t n)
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
    if (o == 0) {
        return 0;
    }
    const char *q = out;
    while (*q != '\0') {
        const char *end = strchr(q, '/');
        size_t seg = (end != NULL) ? (size_t)(end - q) : strlen(q);
        if ((seg == 1 && q[0] == '.') ||
            (seg == 2 && q[0] == '.' && q[1] == '.')) {
            return 0;
        }
        if (end == NULL) {
            break;
        }
        q = end + 1;
    }
    return 1;
}

static int make_fat_path(const char *rel, char *out, size_t n)
{
    if (rel == NULL || rel[0] == '\0') {
        return snprintf(out, n, "/") > 0;
    }
    int m = snprintf(out, n, "/%s", rel);
    return m > 0 && (size_t)m < n;
}

static int host_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static int host_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && MINDA_S_ISDIR(st.st_mode);
}

#if defined(_WIN32)
static int is_drive_prefix(const char *path)
{
    return path[0] != '\0' && path[1] == ':' &&
           ((path[0] >= 'A' && path[0] <= 'Z') ||
            (path[0] >= 'a' && path[0] <= 'z'));
}
#endif

static char *last_host_sep(char *path)
{
    char *slash = strrchr(path, '/');
#if defined(_WIN32)
    char *backslash = strrchr(path, '\\');
    if (backslash != NULL && (slash == NULL || backslash > slash)) {
        slash = backslash;
    }
    if (slash == path + 2 && is_drive_prefix(path)) {
        return NULL; /* C:\ is the filesystem root, not a parent to create */
    }
#endif
    return slash;
}

static int host_join(char *out, size_t n, const char *dir, const char *name)
{
    size_t len = strlen(dir);
    int m = snprintf(out, n, "%s%s%s", dir,
                     (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\'))
                         ? ""
                         : "/",
                     name);
    return m > 0 && (size_t)m < n;
}

static void remove_host_file(const char *path)
{
#if defined(_WIN32)
    (void)SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    (void)DeleteFileA(path);
#else
    (void)chmod(path, 0600);
    (void)unlink(path);
#endif
}

static int ensure_host_dir(const char *path)
{
    if (host_is_dir(path)) {
        return 1;
    }
    if (host_exists(path)) {
        return 0;
    }
    char parent[MINDA_FLOPPY_PATH];
    if (strlen(path) + 1 > sizeof parent) {
        return 0;
    }
    memcpy(parent, path, strlen(path) + 1);
    char *slash = last_host_sep(parent);
    if (slash != NULL && slash != parent) {
        *slash = '\0';
        if (!ensure_host_dir(parent)) {
            return 0;
        }
    }
    return MINDA_MKDIR(path) == 0 || errno == EEXIST;
}

static int ensure_host_parents(const char *path)
{
    char parent[MINDA_FLOPPY_PATH];
    if (strlen(path) + 1 > sizeof parent) {
        return 0;
    }
    memcpy(parent, path, strlen(path) + 1);
#if defined(_WIN32)
    if (is_drive_prefix(parent) && parent[2] == '\0') {
        return 1;
    }
#endif
    char *slash = last_host_sep(parent);
    if (slash == NULL || slash == parent) {
        return 1;
    }
    *slash = '\0';
    return ensure_host_dir(parent);
}

static int path_under(const char *path, const char *filter)
{
    size_t n = strlen(filter);
    return strncmp(path, filter, n) == 0 &&
           (path[n] == '\0' || path[n] == '/');
}

/* ------------------------------------------------------------------ */
/* Host directory iteration                                           */
/* ------------------------------------------------------------------ */
typedef minda_status_t (*host_iter_fn)(const char *name, const char *full,
                                       int is_dir, void *user);

static minda_status_t host_iterate(const char *dir, host_iter_fn fn, void *user)
{
#if defined(_WIN32)
    char pattern[MINDA_FLOPPY_PATH];
    if (!host_join(pattern, sizeof pattern, dir, "*")) {
        return MINDA_E_LIMIT;
    }
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return MINDA_E_IO;
    }
    minda_status_t st = MINDA_OK;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        char full[MINDA_FLOPPY_PATH];
        if (!host_join(full, sizeof full, dir, fd.cFileName)) {
            st = MINDA_E_LIMIT;
            break;
        }
        int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        st = fn(fd.cFileName, full, is_dir, user);
        if (st != MINDA_OK) {
            break;
        }
    } while (FindNextFileA(h, &fd));
    (void)FindClose(h);
    return st;
#else
    DIR *d = opendir(dir);
    if (d == NULL) {
        return MINDA_E_IO;
    }
    minda_status_t st = MINDA_OK;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char full[MINDA_FLOPPY_PATH];
        if (!host_join(full, sizeof full, dir, e->d_name)) {
            st = MINDA_E_LIMIT;
            break;
        }
        struct stat sb;
        if (stat(full, &sb) != 0) {
            continue;
        }
        st = fn(e->d_name, full, MINDA_S_ISDIR(sb.st_mode), user);
        if (st != MINDA_OK) {
            break;
        }
    }
    (void)closedir(d);
    return st;
#endif
}

/* ------------------------------------------------------------------ */
/* Probe                                                              */
/* ------------------------------------------------------------------ */
minda_status_t minda_floppy_probe(const minda_handler_ctx_t *ctx,
                                  minda_image_info_t *info, minda_error_t *err)
{
    if (ctx == NULL || ctx->src_path == NULL || info == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "missing image path");
    }
    FILE *fp = fopen(ctx->src_path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot open '%s'", ctx->src_path);
    }
    uint64_t size = 0;
    unsigned char boot[512];
    minda_floppy_bpb_t bpb;
    minda_status_t st = minda_file_size(fp, &size);
    if (st != MINDA_OK || size < 512 ||
        minda_read_at(fp, 0, boot, sizeof boot) != MINDA_OK ||
        !parse_bpb(boot, size, &bpb)) {
        (void)fclose(fp);
        return minda_set_error(err, MINDA_E_CORRUPT, "floppy",
                               "'%s' is not a valid FAT floppy image",
                               ctx->src_path);
    }
    (void)fclose(fp);

    memset(info, 0, sizeof *info);
    info->format = MINDA_FORMAT_FLOPPY;
    info->size_bytes = size;
    info->sector_size = 512;
    info->sector_count = size / 512u;
    info->track_count = 0;
    info->is_bootable = 1;
    trim_copy(info->volume_label, sizeof info->volume_label,
              (const unsigned char *)bpb.label, strlen(bpb.label));
    if (strcmp(bpb.fs_type, "FAT12") == 0 ||
        strcmp(bpb.fs_type, "FAT16") == 0 ||
        strcmp(bpb.fs_type, "FAT32") == 0) {
        memcpy(info->system_id, bpb.fs_type, strlen(bpb.fs_type) + 1);
    } else {
        (void)snprintf(info->system_id, sizeof info->system_id, "FAT%d",
                       bpb.fat_bits);
    }
    memcpy(info->application_id, bpb.oem, strlen(bpb.oem) + 1);
    return MINDA_OK;
}

/* ------------------------------------------------------------------ */
/* Listing                                                            */
/* ------------------------------------------------------------------ */
typedef struct {
    const minda_list_options_t *opts;
    minda_entry_fn              cb;
    void                       *user;
} floppy_list_ctx_t;

static minda_status_t list_dir(const char *prefix, floppy_list_ctx_t *lc,
                               int depth, minda_error_t *err)
{
    if (depth > 32) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                               "directory nesting too deep");
    }
    char fat_dir[MINDA_FAT_PATH];
    if (!make_fat_path(prefix, fat_dir, sizeof fat_dir)) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                               "path too long");
    }
    FF_DIR dir;
    FILINFO fno;
    FRESULT fr = f_opendir(&dir, fat_dir);
    if (fr != FR_OK) {
        return map_fr(fr, err, "cannot open directory");
    }
    for (;;) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) {
            (void)f_closedir(&dir);
            return map_fr(fr, err, "cannot read directory");
        }
        if (fno.fname[0] == '\0') {
            break;
        }
        if (!lc->opts->include_hidden &&
            (fno.fattrib & (AM_HID | AM_SYS)) != 0) {
            continue;
        }
        char path[MINDA_FLOPPY_PATH];
        int m;
        if (prefix[0] == '\0') {
            m = snprintf(path, sizeof path, "%s", fno.fname);
        } else {
            m = snprintf(path, sizeof path, "%s/%s", prefix, fno.fname);
        }
        if (m <= 0 || (size_t)m >= sizeof path) {
            (void)f_closedir(&dir);
            return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                                   "path too long");
        }
        minda_entry_t e;
        memset(&e, 0, sizeof e);
        if (strlen(path) >= sizeof e.path) {
            (void)f_closedir(&dir);
            return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                                   "entry path too long");
        }
        memcpy(e.path, path, strlen(path) + 1);
        e.size = (uint64_t)fno.fsize;
        if ((fno.fattrib & AM_DIR) != 0) {
            e.flags |= MINDA_ENTRY_DIR;
        }
        if ((fno.fattrib & AM_HID) != 0) {
            e.flags |= MINDA_ENTRY_HIDDEN;
        }
        minda_status_t st = lc->cb(&e, lc->user);
        if (st != MINDA_OK) {
            (void)f_closedir(&dir);
            return st;
        }
        if ((fno.fattrib & AM_DIR) != 0 && lc->opts->recursive) {
            st = list_dir(path, lc, depth + 1, err);
            if (st != MINDA_OK) {
                (void)f_closedir(&dir);
                return st;
            }
        }
    }
    (void)f_closedir(&dir);
    return MINDA_OK;
}

minda_status_t minda_floppy_list(const minda_handler_ctx_t *ctx,
                                 const minda_list_options_t *options,
                                 minda_entry_fn callback, void *user,
                                 minda_error_t *err)
{
    if (ctx == NULL || ctx->src_path == NULL || callback == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "missing image or callback");
    }
    minda_floppy_mount_t m;
    minda_status_t st = floppy_mount(ctx->src_path, 0, &m, err);
    if (st != MINDA_OK) {
        return st;
    }
    minda_list_options_t defaults = minda_list_options_default();
    const minda_list_options_t *opts = (options != NULL) ? options : &defaults;
    floppy_list_ctx_t lc = {opts, callback, user};

    char start[MINDA_FLOPPY_PATH] = "";
    if (opts->subtree != NULL && opts->subtree[0] != '\0') {
        if (!normalize_rel(opts->subtree, start, sizeof start)) {
            floppy_unmount(&m);
            return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                                   "invalid subtree '%s'", opts->subtree);
        }
    }
    st = list_dir(start, &lc, 0, err);
    floppy_unmount(&m);
    return st;
}

/* ------------------------------------------------------------------ */
/* Extraction                                                         */
/* ------------------------------------------------------------------ */
static minda_status_t extract_file(const char *rel, const char *host_path,
                                   const minda_extract_options_t *opts,
                                   minda_error_t *err)
{
    char fat_path[MINDA_FAT_PATH];
    if (!make_fat_path(rel, fat_path, sizeof fat_path)) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    FIL fil;
    FRESULT fr = f_open(&fil, fat_path, FA_READ);
    if (fr != FR_OK) {
        return map_fr(fr, err, "cannot open file");
    }
    if (host_exists(host_path)) {
        if (!opts->overwrite) {
            (void)f_close(&fil);
            return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                                   "'%s' already exists", host_path);
        }
        remove_host_file(host_path);
    }
    if (!ensure_host_parents(host_path)) {
        (void)f_close(&fil);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot create parent of '%s'", host_path);
    }
    FILE *out = fopen(host_path, "wb");
    if (out == NULL) {
        (void)f_close(&fil);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot write '%s'", host_path);
    }
    BYTE buf[4096];
    UINT br = 0;
    int ok = 1;
    for (;;) {
        fr = f_read(&fil, buf, (UINT)sizeof buf, &br);
        if (fr != FR_OK) {
            ok = 0;
            break;
        }
        if (br == 0) {
            break;
        }
        if (fwrite(buf, 1, (size_t)br, out) != (size_t)br) {
            ok = 0;
            break;
        }
    }
    (void)f_close(&fil);
    if (fclose(out) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove_host_file(host_path);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot extract '%s'", rel);
    }
    return MINDA_OK;
}

static minda_status_t extract_dir(const char *prefix, const char *host_dir,
                                  const minda_extract_options_t *opts,
                                  const char *filter, int depth,
                                  minda_error_t *err)
{
    if (depth > 32) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                               "directory nesting too deep");
    }
    char fat_dir[MINDA_FAT_PATH];
    if (!make_fat_path(prefix, fat_dir, sizeof fat_dir)) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    FF_DIR dir;
    FILINFO fno;
    FRESULT fr = f_opendir(&dir, fat_dir);
    if (fr != FR_OK) {
        return map_fr(fr, err, "cannot open directory");
    }
    for (;;) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) {
            (void)f_closedir(&dir);
            return map_fr(fr, err, "cannot read directory");
        }
        if (fno.fname[0] == '\0') {
            break;
        }
        char rel[MINDA_FLOPPY_PATH];
        int m;
        if (prefix[0] == '\0') {
            m = snprintf(rel, sizeof rel, "%s", fno.fname);
        } else {
            m = snprintf(rel, sizeof rel, "%s/%s", prefix, fno.fname);
        }
        if (m <= 0 || (size_t)m >= sizeof rel) {
            (void)f_closedir(&dir);
            return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                                   "path too long");
        }
        char child_host[MINDA_FLOPPY_PATH];
        m = snprintf(child_host, sizeof child_host, "%s/%s", host_dir,
                     fno.fname);
        if (m <= 0 || (size_t)m >= sizeof child_host) {
            (void)f_closedir(&dir);
            return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                                   "path too long");
        }
        minda_status_t st;
        if ((fno.fattrib & AM_DIR) != 0) {
            if (filter != NULL && !path_under(rel, filter) &&
                !path_under(filter, rel)) {
                continue;
            }
            if (!ensure_host_dir(child_host)) {
                (void)f_closedir(&dir);
                return minda_set_error(err, MINDA_E_IO, "floppy",
                                       "cannot create '%s'", child_host);
            }
            st = extract_dir(rel, child_host, opts, filter, depth + 1, err);
        } else {
            if (filter != NULL && !path_under(rel, filter)) {
                continue;
            }
            st = extract_file(rel, child_host, opts, err);
        }
        if (st != MINDA_OK) {
            (void)f_closedir(&dir);
            return st;
        }
    }
    (void)f_closedir(&dir);
    return MINDA_OK;
}

minda_status_t minda_floppy_extract(const minda_handler_ctx_t *ctx,
                                    const char *dest_dir,
                                    const minda_extract_options_t *options,
                                    minda_error_t *err)
{
    if (ctx == NULL || ctx->src_path == NULL || dest_dir == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "missing image or destination");
    }
    minda_extract_options_t defaults = minda_extract_options_default();
    const minda_extract_options_t *opts =
        (options != NULL) ? options : &defaults;
    if (!ensure_host_dir(dest_dir)) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot create '%s'", dest_dir);
    }
    char filter[MINDA_FLOPPY_PATH];
    const char *filter_ptr = NULL;
    if (opts->path_filter != NULL && opts->path_filter[0] != '\0') {
        if (!normalize_rel(opts->path_filter, filter, sizeof filter)) {
            return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                                   "invalid path filter '%s'",
                                   opts->path_filter);
        }
        filter_ptr = filter;
    }

    minda_floppy_mount_t m;
    minda_status_t st = floppy_mount(ctx->src_path, 0, &m, err);
    if (st != MINDA_OK) {
        return st;
    }
    st = extract_dir("", dest_dir, opts, filter_ptr, 0, err);
    floppy_unmount(&m);
    return st;
}

/* ------------------------------------------------------------------ */
/* Add / remove                                                       */
/* ------------------------------------------------------------------ */
static minda_status_t remove_dir_rec(const char *fat_path, minda_error_t *err);

static minda_status_t ensure_fat_dirs(const char *rel, minda_error_t *err)
{
    char tmp[MINDA_FAT_PATH];
    int m = snprintf(tmp, sizeof tmp, "/%s", rel);
    if (m <= 0 || (size_t)m >= sizeof tmp) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    for (char *p = tmp + 1; *p != '\0'; ++p) {
        if (*p != '/') {
            continue;
        }
        *p = '\0';
        FILINFO fno;
        FRESULT fr = f_stat(tmp, &fno);
        if (fr == FR_NO_FILE || fr == FR_NO_PATH) {
            fr = f_mkdir(tmp);
            if (fr != FR_OK && fr != FR_EXIST) {
                *p = '/';
                return map_fr(fr, err, "cannot create directory");
            }
        } else if (fr != FR_OK) {
            *p = '/';
            return map_fr(fr, err, "cannot inspect directory");
        } else if ((fno.fattrib & AM_DIR) == 0) {
            *p = '/';
            return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                                   "'%s' is not a directory", tmp);
        }
        *p = '/';
    }
    FILINFO fno;
    FRESULT fr = f_stat(tmp, &fno);
    if (fr == FR_NO_FILE || fr == FR_NO_PATH) {
        fr = f_mkdir(tmp);
        if (fr != FR_OK && fr != FR_EXIST) {
            return map_fr(fr, err, "cannot create directory");
        }
    } else if (fr != FR_OK) {
        return map_fr(fr, err, "cannot inspect directory");
    } else if ((fno.fattrib & AM_DIR) == 0) {
        return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                               "'%s' is not a directory", tmp);
    }
    return MINDA_OK;
}

static minda_status_t add_one_file(const char *host_path, const char *rel,
                                   int overwrite, minda_error_t *err)
{
    char dest[MINDA_FAT_PATH];
    if (!make_fat_path(rel, dest, sizeof dest)) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    FILINFO fno;
    FRESULT fr = f_stat(dest, &fno);
    if (fr == FR_OK) {
        if (!overwrite) {
            return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                                   "'%s' already exists", rel);
        }
        if ((fno.fattrib & AM_DIR) != 0) {
            minda_status_t st = remove_dir_rec(dest, err);
            if (st != MINDA_OK) {
                return st;
            }
        } else {
            fr = f_unlink(dest);
            if (fr != FR_OK) {
                return map_fr(fr, err, "cannot replace existing file");
            }
        }
    } else if (fr != FR_NO_FILE && fr != FR_NO_PATH) {
        return map_fr(fr, err, "cannot inspect destination");
    }

    FILE *in = fopen(host_path, "rb");
    if (in == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot open '%s'", host_path);
    }
    FIL fil;
    fr = f_open(&fil, dest, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) {
        (void)fclose(in);
        return map_fr(fr, err, "cannot create file");
    }
    BYTE buf[4096];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        UINT bw = 0;
        fr = f_write(&fil, buf, (UINT)n, &bw);
        if (fr != FR_OK || bw != (UINT)n) {
            ok = 0;
            break;
        }
    }
    if (ferror(in)) {
        ok = 0;
    }
    (void)fclose(in);
    if (f_close(&fil) != FR_OK) {
        ok = 0;
    }
    if (!ok) {
        (void)f_unlink(dest);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot write '%s'", rel);
    }
    return MINDA_OK;
}

typedef struct {
    const char *dest_rel;
    int         create_parents;
    int         overwrite;
    int         depth;
    minda_error_t *err;
} add_dir_ctx_t;

static minda_status_t add_dir_rec(const char *host_dir, const char *dest_rel,
                                  int create_parents, int overwrite, int depth,
                                  minda_error_t *err);

static minda_status_t add_child_cb(const char *name, const char *full,
                                   int is_dir, void *user)
{
    add_dir_ctx_t *c = (add_dir_ctx_t *)user;
    char rel[MINDA_FLOPPY_PATH];
    int m;
    if (c->dest_rel[0] == '\0') {
        m = snprintf(rel, sizeof rel, "%s", name);
    } else {
        m = snprintf(rel, sizeof rel, "%s/%s", c->dest_rel, name);
    }
    if (m <= 0 || (size_t)m >= sizeof rel) {
        return minda_set_error(c->err, MINDA_E_LIMIT, "floppy",
                               "path too long");
    }
    if (is_dir) {
        return add_dir_rec(full, rel, c->create_parents, c->overwrite,
                           c->depth + 1, c->err);
    }
    return add_one_file(full, rel, c->overwrite, c->err);
}

static minda_status_t add_dir_rec(const char *host_dir, const char *dest_rel,
                                  int create_parents, int overwrite, int depth,
                                  minda_error_t *err)
{
    if (depth > 32) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy",
                               "directory nesting too deep");
    }
    char dest[MINDA_FAT_PATH];
    if (!make_fat_path(dest_rel, dest, sizeof dest)) {
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    FILINFO fno;
    FRESULT fr;
    if (dest_rel[0] == '\0') {
        memset(&fno, 0, sizeof fno);
        fno.fattrib = AM_DIR;
        fr = FR_OK;
    } else {
        fr = f_stat(dest, &fno);
        if (fr == FR_NO_FILE || fr == FR_NO_PATH) {
            if (!create_parents) {
                return minda_set_error(err, MINDA_E_NOT_FOUND, "floppy",
                                       "parent of '%s' does not exist",
                                       dest_rel);
            }
            minda_status_t st = ensure_fat_dirs(dest_rel, err);
            if (st != MINDA_OK) {
                return st;
            }
            fr = f_mkdir(dest);
            if (fr != FR_OK && fr != FR_EXIST) {
                return map_fr(fr, err, "cannot create directory");
            }
        } else if (fr != FR_OK) {
            return map_fr(fr, err, "cannot inspect destination");
        } else if ((fno.fattrib & AM_DIR) == 0) {
            return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                                   "'%s' exists and is not a directory",
                                   dest_rel);
        }
    }

    add_dir_ctx_t c = {dest_rel, create_parents, overwrite, depth, err};
    return host_iterate(host_dir, add_child_cb, &c);
}

static const char *path_basename(const char *path)
{
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    return base;
}

static int derive_dest(const char *host_path, const char *dest_path,
                       int host_is_directory, char *out, size_t n)
{
    const char *base = path_basename(host_path);
    int trailing = dest_path != NULL && dest_path[0] != '\0' &&
                   dest_path[strlen(dest_path) - 1] == '/';
    if (host_is_directory) {
        if (dest_path == NULL || dest_path[0] == '\0') {
            int m = snprintf(out, n, "%s", base);
            return m > 0 && (size_t)m < n;
        }
        if (strcmp(dest_path, "/") == 0) {
            out[0] = '\0';
            return 1;
        }
        return normalize_rel(dest_path, out, n);
    }
    if (dest_path == NULL || dest_path[0] == '\0' ||
        strcmp(dest_path, "/") == 0) {
        int m = snprintf(out, n, "%s", base);
        return m > 0 && (size_t)m < n;
    }
    if (trailing) {
        char dir[MINDA_FLOPPY_PATH];
        if (!normalize_rel(dest_path, dir, sizeof dir)) {
            return 0;
        }
        int m = snprintf(out, n, "%s/%s", dir, base);
        return m > 0 && (size_t)m < n;
    }
    return normalize_rel(dest_path, out, n);
}

minda_status_t minda_floppy_add(const char *image_path, const char *host_path,
                                const char *dest_path,
                                const minda_edit_options_t *options,
                                minda_error_t *err)
{
    if (image_path == NULL || host_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "image and host path are required");
    }
    if (!host_exists(host_path)) {
        return minda_set_error(err, MINDA_E_NOT_FOUND, "floppy",
                               "'%s' does not exist", host_path);
    }
    int create_parents = (options != NULL) ? options->create_parents : 0;
    int overwrite = (options != NULL) ? options->overwrite_existing_entry : 0;

    char rel[MINDA_FLOPPY_PATH];
    if (!derive_dest(host_path, dest_path, host_is_dir(host_path), rel,
                     sizeof rel)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "invalid path '%s'",
                               dest_path != NULL ? dest_path : "");
    }

    minda_floppy_mount_t m;
    minda_status_t st = floppy_mount(image_path, 1, &m, err);
    if (st != MINDA_OK) {
        return st;
    }
    if (host_is_dir(host_path)) {
        st = add_dir_rec(host_path, rel, create_parents, overwrite, 0, err);
    } else {
        char parent[MINDA_FLOPPY_PATH];
        memcpy(parent, rel, strlen(rel) + 1);
        char *slash = strrchr(parent, '/');
        if (slash != NULL) {
            *slash = '\0';
            if (!create_parents) {
                char fat_parent[MINDA_FAT_PATH];
                FILINFO fno;
                if (!make_fat_path(parent, fat_parent, sizeof fat_parent) ||
                    f_stat(fat_parent, &fno) != FR_OK ||
                    (fno.fattrib & AM_DIR) == 0) {
                    floppy_unmount(&m);
                    return minda_set_error(err, MINDA_E_NOT_FOUND, "floppy",
                                           "parent of '%s' does not exist",
                                           rel);
                }
            } else {
                st = ensure_fat_dirs(parent, err);
                if (st != MINDA_OK) {
                    floppy_unmount(&m);
                    return st;
                }
            }
        }
        st = add_one_file(host_path, rel, overwrite, err);
    }
    floppy_unmount(&m);
    return st;
}

static minda_status_t remove_dir_rec(const char *fat_path, minda_error_t *err)
{
    FF_DIR dir;
    FILINFO fno;
    FRESULT fr = f_opendir(&dir, fat_path);
    if (fr != FR_OK) {
        return map_fr(fr, err, "cannot open directory");
    }
    char **names = NULL;
    size_t count = 0;
    size_t cap = 0;
    minda_status_t st = MINDA_OK;
    for (;;) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) {
            st = map_fr(fr, err, "cannot read directory");
            break;
        }
        if (fno.fname[0] == '\0') {
            break;
        }
        if (count == cap) {
            size_t ncap = (cap == 0) ? 16 : cap * 2;
            char **nn = (char **)realloc(names, ncap * sizeof *nn);
            if (nn == NULL) {
                st = minda_set_error(err, MINDA_E_NOMEM, "floppy",
                                     "out of memory");
                break;
            }
            names = nn;
            cap = ncap;
        }
        names[count] = (char *)malloc(strlen(fno.fname) + 1);
        if (names[count] == NULL) {
            st = minda_set_error(err, MINDA_E_NOMEM, "floppy",
                                 "out of memory");
            break;
        }
        memcpy(names[count], fno.fname, strlen(fno.fname) + 1);
        ++count;
    }
    (void)f_closedir(&dir);

    for (size_t i = 0; st == MINDA_OK && i < count; ++i) {
        char child[MINDA_FAT_PATH];
        int m = snprintf(child, sizeof child, "%s/%s", fat_path, names[i]);
        if (m <= 0 || (size_t)m >= sizeof child) {
            st = minda_set_error(err, MINDA_E_LIMIT, "floppy",
                                 "path too long");
            break;
        }
        FILINFO ci;
        fr = f_stat(child, &ci);
        if (fr != FR_OK) {
            st = map_fr(fr, err, "cannot inspect child");
            break;
        }
        if ((ci.fattrib & AM_DIR) != 0) {
            st = remove_dir_rec(child, err);
        } else {
            fr = f_unlink(child);
            if (fr != FR_OK) {
                st = map_fr(fr, err, "cannot remove file");
            }
        }
    }
    for (size_t i = 0; i < count; ++i) {
        free(names[i]);
    }
    free(names);
    if (st != MINDA_OK) {
        return st;
    }
    fr = f_unlink(fat_path);
    return map_fr(fr, err, "cannot remove directory");
}

minda_status_t minda_floppy_remove(const char *image_path,
                                   const char *dest_path,
                                   const minda_edit_options_t *options,
                                   minda_error_t *err)
{
    (void)options;
    if (image_path == NULL || dest_path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "image and entry path are required");
    }
    char rel[MINDA_FLOPPY_PATH];
    if (!normalize_rel(dest_path, rel, sizeof rel)) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "invalid path '%s'", dest_path);
    }
    minda_floppy_mount_t m;
    minda_status_t st = floppy_mount(image_path, 1, &m, err);
    if (st != MINDA_OK) {
        return st;
    }
    char fat_path[MINDA_FAT_PATH];
    if (!make_fat_path(rel, fat_path, sizeof fat_path)) {
        floppy_unmount(&m);
        return minda_set_error(err, MINDA_E_LIMIT, "floppy", "path too long");
    }
    FILINFO fno;
    FRESULT fr = f_stat(fat_path, &fno);
    if (fr != FR_OK) {
        floppy_unmount(&m);
        return map_fr(fr, err, "entry not found");
    }
    if ((fno.fattrib & AM_DIR) != 0) {
        st = remove_dir_rec(fat_path, err);
    } else {
        fr = f_unlink(fat_path);
        st = map_fr(fr, err, "cannot remove file");
    }
    floppy_unmount(&m);
    return st;
}

/* ------------------------------------------------------------------ */
/* Creation / boot sector                                             */
/* ------------------------------------------------------------------ */
static uint64_t floppy_size_bytes(minda_floppy_size_t size)
{
    switch (size) {
    case MINDA_FLOPPY_360K:  return 368640u;
    case MINDA_FLOPPY_720K:  return 737280u;
    case MINDA_FLOPPY_1200K: return 1228800u;
    case MINDA_FLOPPY_1440K: return 1474560u;
    case MINDA_FLOPPY_2880K: return 2949120u;
    default:                 return 0;
    }
}

static uint16_t floppy_root_entries(minda_floppy_size_t size)
{
    switch (size) {
    case MINDA_FLOPPY_360K:
    case MINDA_FLOPPY_720K:  return 112;
    case MINDA_FLOPPY_1200K:
    case MINDA_FLOPPY_1440K: return 224;
    case MINDA_FLOPPY_2880K: return 240;
    default:                 return 224;
    }
}

static int read_bpb_file(const char *path, minda_floppy_bpb_t *bpb)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0;
    }
    uint64_t size = 0;
    unsigned char boot[512];
    int ok = (minda_file_size(fp, &size) == MINDA_OK && size >= 512 &&
              minda_read_at(fp, 0, boot, sizeof boot) == MINDA_OK &&
              parse_bpb(boot, size, bpb));
    (void)fclose(fp);
    return ok;
}

static int patch_bpb_strings(const char *path, const char *oem,
                             const char *label)
{
    if ((oem == NULL || oem[0] == '\0') &&
        (label == NULL || label[0] == '\0')) {
        return 1;
    }
    FILE *fp = fopen(path, "r+b");
    if (fp == NULL) {
        return 0;
    }
    unsigned char boot[512];
    int ok = fread(boot, 1, sizeof boot, fp) == sizeof boot;
    if (ok) {
        if (oem != NULL && oem[0] != '\0') {
            memset(boot + 3, ' ', 8);
            size_t n = strlen(oem);
            if (n > 8) {
                n = 8;
            }
            memcpy(boot + 3, oem, n);
        }
        if (label != NULL && label[0] != '\0') {
            memset(boot + 43, ' ', 11);
            size_t n = strlen(label);
            if (n > 11) {
                n = 11;
            }
            memcpy(boot + 43, label, n);
        }
        ok = MINDA_FSEEK64(fp, 0, SEEK_SET) == 0 &&
             fwrite(boot, 1, sizeof boot, fp) == sizeof boot &&
             fflush(fp) == 0;
    }
    (void)fclose(fp);
    return ok;
}

minda_status_t minda_create_floppy(const char *path,
                                   const minda_create_floppy_options_t *options,
                                   minda_error_t *err)
{
    if (path == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "output path is required");
    }
    minda_create_floppy_options_t defaults =
        minda_create_floppy_options_default();
    const minda_create_floppy_options_t *opts =
        (options != NULL) ? options : &defaults;
    uint64_t size = floppy_size_bytes(opts->size);
    if (size == 0) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "unsupported floppy size");
    }
    if (opts->fat_bits != 0 && opts->fat_bits != 12 && opts->fat_bits != 16) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "FAT type must be 12 or 16");
    }
    if (host_exists(path) && !opts->overwrite) {
        return minda_set_error(err, MINDA_E_ALREADY_EXISTS, "floppy",
                               "'%s' already exists", path);
    }

    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot create '%s'", path);
    }
    int ok = MINDA_FSEEK64(fp, (long long)(size - 1), SEEK_SET) == 0 &&
             fputc(0, fp) != EOF && fflush(fp) == 0;
    if (fclose(fp) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove_host_file(path);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot size '%s'", path);
    }

    minda_floppy_mount_t m;
    minda_status_t st = floppy_open_raw(path, 1, &m, err);
    if (st != MINDA_OK) {
        remove_host_file(path);
        return st;
    }
    MKFS_PARM mp;
    memset(&mp, 0, sizeof mp);
    mp.fmt = (BYTE)(FM_FAT | FM_SFD);
    mp.n_fat = 2;
    mp.align = 0;
    mp.n_root = floppy_root_entries(opts->size);
    mp.au_size = 0;
    BYTE work[4096];
    FRESULT fr = f_mkfs("", &mp, work, (UINT)sizeof work);
    if (fr != FR_OK) {
        floppy_close_raw(&m);
        remove_host_file(path);
        return map_fr(fr, err, "cannot format image");
    }
    fr = f_mount(&m.fs, "", 1);
    if (fr != FR_OK) {
        floppy_close_raw(&m);
        remove_host_file(path);
        return map_fr(fr, err, "cannot mount formatted image");
    }
    if (opts->volume_label != NULL && opts->volume_label[0] != '\0') {
        fr = f_setlabel(opts->volume_label);
        if (fr != FR_OK) {
            (void)f_mount(NULL, "", 0);
            floppy_close_raw(&m);
            remove_host_file(path);
            return map_fr(fr, err, "cannot set volume label");
        }
    }
    (void)f_mount(NULL, "", 0);
    floppy_close_raw(&m);

    if (!patch_bpb_strings(path, opts->oem_name, opts->volume_label)) {
        remove_host_file(path);
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot patch BPB strings");
    }
    minda_floppy_bpb_t bpb;
    if (!read_bpb_file(path, &bpb)) {
        remove_host_file(path);
        return minda_set_error(err, MINDA_E_INTERNAL, "floppy",
                               "formatted image has an invalid BPB");
    }
    if (opts->fat_bits != 0 && bpb.fat_bits != opts->fat_bits) {
        remove_host_file(path);
        return minda_set_error(err, MINDA_E_UNSUPPORTED_FEATURE, "floppy",
                               "this size cannot be formatted as FAT%d",
                               opts->fat_bits);
    }
    return MINDA_OK;
}

minda_create_floppy_options_t minda_create_floppy_options_default(void)
{
    minda_create_floppy_options_t o;
    memset(&o, 0, sizeof o);
    o.size = MINDA_FLOPPY_1440K;
    o.fat_bits = 0;
    o.volume_label = "MINDAISO";
    o.oem_name = "MINDAISO";
    return o;
}

minda_boot_sector_options_t minda_boot_sector_options_default(void)
{
    minda_boot_sector_options_t o;
    memset(&o, 0, sizeof o);
    o.preserve_bpb = 1;
    return o;
}

minda_status_t minda_read_boot_sector(const char *path,
                                      unsigned char out[MINDA_BOOT_SECTOR_SIZE],
                                      minda_error_t *err)
{
    if (path == NULL || out == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "path and output are required");
    }
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot open '%s'", path);
    }
    size_t n = fread(out, 1, MINDA_BOOT_SECTOR_SIZE, fp);
    (void)fclose(fp);
    if (n != (size_t)MINDA_BOOT_SECTOR_SIZE) {
        return minda_set_error(err, MINDA_E_CORRUPT, "floppy",
                               "'%s' is too short for a boot sector", path);
    }
    return MINDA_OK;
}

minda_status_t minda_write_boot_sector(
    const char *path, const unsigned char sector[MINDA_BOOT_SECTOR_SIZE],
    const minda_boot_sector_options_t *options, minda_error_t *err)
{
    if (path == NULL || sector == NULL) {
        return minda_set_error(err, MINDA_E_INVALID_ARG, "floppy",
                               "path and sector are required");
    }
    minda_boot_sector_options_t defaults =
        minda_boot_sector_options_default();
    const minda_boot_sector_options_t *opts =
        (options != NULL) ? options : &defaults;
    FILE *fp = fopen(path, "r+b");
    if (fp == NULL) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot open '%s'", path);
    }
    unsigned char buf[MINDA_BOOT_SECTOR_SIZE];
    memcpy(buf, sector, sizeof buf);
    if (opts->preserve_bpb) {
        unsigned char old[MINDA_BOOT_SECTOR_SIZE];
        if (fread(old, 1, sizeof old, fp) == sizeof old) {
            memcpy(buf + 3, old + 3, 59);
        }
    }
    int ok = MINDA_FSEEK64(fp, 0, SEEK_SET) == 0 &&
             fwrite(buf, 1, sizeof buf, fp) == sizeof buf && fflush(fp) == 0;
    if (fclose(fp) != 0) {
        ok = 0;
    }
    if (!ok) {
        return minda_set_error(err, MINDA_E_IO, "floppy",
                               "cannot write boot sector to '%s'", path);
    }
    return MINDA_OK;
}

const minda_format_handler_t minda_handler_floppy = {
    MINDA_FORMAT_FLOPPY,
    "floppy",
    NULL, /* to_iso: floppy images are not converted to ISO 9660 */
    minda_floppy_probe,
    minda_floppy_list,
    minda_floppy_extract,
    minda_floppy_add,
    minda_floppy_remove
};
