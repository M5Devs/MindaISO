/*
 * mindaiso_status.c - version, status and format-name helpers.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */
#include "mindaiso.h"

#include <string.h>

const char *minda_version_string(void)
{
    return MINDAISO_VERSION_STRING;
}

uint32_t minda_abi_version(void)
{
    return MINDAISO_ABI_VERSION;
}

const char *minda_status_string(minda_status_t status)
{
    switch (status) {
    case MINDA_OK:                    return "ok";
    case MINDA_E_INVALID_ARG:         return "invalid-argument";
    case MINDA_E_IO:                  return "io-error";
    case MINDA_E_NOMEM:               return "out-of-memory";
    case MINDA_E_UNRECOGNIZED_FORMAT: return "unrecognized-format";
    case MINDA_E_UNSUPPORTED_FORMAT:  return "unsupported-format";
    case MINDA_E_CORRUPT:             return "corrupt-image";
    case MINDA_E_UNSUPPORTED_FEATURE: return "unsupported-feature";
    case MINDA_E_NOT_FOUND:           return "not-found";
    case MINDA_E_ALREADY_EXISTS:      return "already-exists";
    case MINDA_E_CANCELLED:           return "cancelled";
    case MINDA_E_READ_ONLY:           return "read-only";
    case MINDA_E_PERMISSION:          return "permission-denied";
    case MINDA_E_LIMIT:               return "limit-exceeded";
    case MINDA_E_STATE:               return "invalid-state";
    case MINDA_E_NOT_IMPLEMENTED:     return "not-implemented";
    case MINDA_E_INTERNAL:            return "internal-error";
    default:                          return "unknown-status";
    }
}

int minda_status_is_error(minda_status_t status)
{
    return status != MINDA_OK;
}

void minda_error_clear(minda_error_t *err)
{
    if (err != NULL) {
        err->code = MINDA_OK;
        err->message[0] = '\0';
        err->context[0] = '\0';
    }
}

const char *minda_progress_stage_name(minda_progress_stage_t stage)
{
    switch (stage) {
    case MINDA_STAGE_DETECT:  return "detect";
    case MINDA_STAGE_OPEN:    return "open";
    case MINDA_STAGE_PARSE:   return "parse";
    case MINDA_STAGE_CONVERT: return "convert";
    case MINDA_STAGE_EXTRACT: return "extract";
    case MINDA_STAGE_WRITE:   return "write";
    case MINDA_STAGE_VERIFY:  return "verify";
    case MINDA_STAGE_DONE:    return "done";
    default:                  return "unknown-stage";
    }
}

const char *minda_format_name(minda_format_t format)
{
    switch (format) {
    case MINDA_FORMAT_UNKNOWN: return "unknown";
    case MINDA_FORMAT_ISO:     return "iso";
    case MINDA_FORMAT_BINCUE:  return "bincue";
    case MINDA_FORMAT_DAA:     return "daa";
    case MINDA_FORMAT_UIF:     return "uif";
    case MINDA_FORMAT_NRG:     return "nrg";
    case MINDA_FORMAT_MDF:     return "mdf";
    case MINDA_FORMAT_CDI:     return "cdi";
    case MINDA_FORMAT_CDRDAO:  return "cdrdao";
    case MINDA_FORMAT_FLOPPY:  return "floppy";
    default:                   return "unknown";
    }
}

minda_format_t minda_format_from_name(const char *name)
{
    if (name == NULL) {
        return MINDA_FORMAT_UNKNOWN;
    }
    for (int f = 1; f < (int)MINDA_FORMAT_COUNT; ++f) {
        if (strcmp(name, minda_format_name((minda_format_t)f)) == 0) {
            return (minda_format_t)f;
        }
    }
    return MINDA_FORMAT_UNKNOWN;
}

uint32_t minda_format_capabilities(minda_format_t format)
{
    switch (format) {
    case MINDA_FORMAT_ISO:
        return MINDA_CAP_READ | MINDA_CAP_CONVERT | MINDA_CAP_EXTRACT |
               MINDA_CAP_WRITE | MINDA_CAP_EDIT;
    case MINDA_FORMAT_BINCUE:
    case MINDA_FORMAT_DAA:
    case MINDA_FORMAT_UIF:
    case MINDA_FORMAT_NRG:
    case MINDA_FORMAT_MDF:
    case MINDA_FORMAT_CDI:
        return MINDA_CAP_READ | MINDA_CAP_CONVERT;
    case MINDA_FORMAT_FLOPPY:
        return MINDA_CAP_READ | MINDA_CAP_EXTRACT | MINDA_CAP_WRITE |
               MINDA_CAP_EDIT;
    case MINDA_FORMAT_CDRDAO:
    case MINDA_FORMAT_UNKNOWN:
    default:
        return MINDA_CAP_NONE;
    }
}
