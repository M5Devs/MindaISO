/*
 * test_c_api.c - compiled as C11 to prove the public header is C-compatible
 * and that every declared entry point links against libmindaiso.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mindaiso.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            (void)printf("FAIL: %s (line %d)\n", #cond, __LINE__);            \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

int main(void)
{
    CHECK(minda_version_string() != NULL);
    CHECK(minda_abi_version() == MINDAISO_ABI_VERSION);

    minda_error_t err;
    minda_error_clear(&err);

    /* Every declared symbol must be linkable from C. */
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    (void)minda_detect_format_lenient("/definitely/missing.iso", &fmt, &err);
    (void)minda_detect_format("/definitely/missing.iso", &fmt, &err);

    unsigned char buf[8] = {0};
    (void)minda_detect_format_from_memory(buf, sizeof buf, &fmt);

    minda_image_t *img = NULL;
    (void)minda_image_open("/x", NULL, &img, &err);
    (void)minda_image_get_info(img, NULL, &err);
    (void)minda_image_close(img);

    (void)minda_list_contents("/x", NULL, NULL, NULL, &err);
    (void)minda_convert_to_iso("/a", "/b.iso", NULL, &err);
    (void)minda_extract_image("/a", "/dir", NULL, &err);
    (void)minda_add_file("/a.iso", "/host", "/img", NULL, &err);
    (void)minda_remove_file("/a.iso", "/img", NULL, &err);

    CHECK(minda_status_is_error(MINDA_OK) == 0);
    CHECK(minda_status_is_error(MINDA_E_IO) == 1);

    if (failures == 0) {
        (void)printf("c_api_smoke: all checks passed\n");
        return 0;
    }
    (void)printf("c_api_smoke: %d failure(s)\n", failures);
    return 1;
}
