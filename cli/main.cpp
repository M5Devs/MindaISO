// mindaiso-cli - fast command-line frontend for libmindaiso.
//
// Supports human-readable output and a machine-readable `--json` mode with a
// single consistent envelope: {"ok":true,...} on success and
// {"ok":false,"status":...,"context":...,"message":...} on failure.
//
// All disc-image work is delegated to libmindaiso; this file only parses
// arguments, formats output and maps status codes to exit codes.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "mindaiso.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

struct GlobalOptions {
    bool json = false;
    bool overwrite = false;
    int track = 0; /* 0 = auto */
};

std::string json_escape(std::string_view in)
{
    std::string out;
    out.reserve(in.size() + 8);
    for (const char ch : in) {
        switch (ch) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x",
                              static_cast<unsigned>(ch));
                out += buf;
            } else {
                out += ch;
            }
        }
    }
    return out;
}

std::string human_size(std::uint64_t bytes)
{
    const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    char buf[64];
    std::snprintf(buf, sizeof buf, (unit == 0) ? "%.0f %s" : "%.2f %s",
                  value, units[unit]);
    return buf;
}

void report_error(const minda_error_t &err, bool json)
{
    if (json) {
        std::printf("{\"ok\":false,\"status\":\"%s\",\"code\":%d,"
                    "\"context\":\"%s\",\"message\":\"%s\"}\n",
                    minda_status_string(err.code), static_cast<int>(err.code),
                    json_escape(err.context).c_str(),
                    json_escape(err.message).c_str());
    } else {
        std::fprintf(stderr, "mindaiso: %s: %s\n",
                     minda_status_string(err.code), err.message);
        if (err.context[0] != '\0') {
            std::fprintf(stderr, "  (in %s)\n", err.context);
        }
    }
}

void print_usage()
{
    std::printf(
        "mindaiso-cli %s - disc image Swiss Army knife\n\n"
        "Usage: mindaiso-cli [--json] [--overwrite] [--track N] <command> ...\n\n"
        "Commands:\n"
        "  info <image>              Show format, size and capabilities\n"
        "  detect <image>            Print the detected format\n"
        "  list <image>              List filesystem contents\n"
        "  extract <image> <dir>     Extract any supported image into <dir>\n"
        "  convert <src> <dst.iso>   Convert any image to ISO 9660\n"
        "  add <iso> <host> <path>   Add/replace a file inside an ISO\n"
        "  remove <iso> <path>       Remove a file from an ISO\n"
        "  version                   Print the library version\n"
        "  help                      Show this help\n\n"
        "Global options:\n"
        "  --json                    Machine-readable output\n"
        "  --overwrite               Replace existing output/entries\n"
        "  --track N                 Select track N (default: first data track)\n",
        minda_version_string());
}

int cmd_version(const GlobalOptions &g)
{
    if (g.json) {
        std::printf("{\"ok\":true,\"name\":\"mindaiso\",\"version\":\"%s\","
                    "\"abi\":%u,\"gpl\":%s}\n",
                    minda_version_string(), minda_abi_version(),
#ifdef MINDA_ENABLE_GPL
                    "true"
#else
                    "false"
#endif
        );
    } else {
        std::printf("mindaiso %s (ABI %u, GPL module %s)\n",
                    minda_version_string(), minda_abi_version(),
#ifdef MINDA_ENABLE_GPL
                    "on"
#else
                    "off"
#endif
        );
    }
    return kExitOk;
}

int cmd_detect(const GlobalOptions &g, const std::string &path)
{
    minda_format_t fmt = MINDA_FORMAT_UNKNOWN;
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_detect_format(path.c_str(), &fmt, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"path\":\"%s\",\"format\":\"%s\"}\n",
                    json_escape(path).c_str(), minda_format_name(fmt));
    } else {
        std::printf("%s\n", minda_format_name(fmt));
    }
    return kExitOk;
}

int cmd_info(const GlobalOptions &g, const std::string &path)
{
    minda_image_t *image = nullptr;
    minda_open_options_t opts = minda_open_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_image_open(path.c_str(), &opts, &image, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    minda_image_info_t info;
    st = minda_image_get_info(image, &info, &err);
    (void)minda_image_close(image);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    const std::uint32_t caps = minda_format_capabilities(info.format);

    if (g.json) {
        std::printf("{\"ok\":true,\"path\":\"%s\",\"format\":\"%s\","
                    "\"size_bytes\":%llu,\"sector_size\":%u,"
                    "\"sector_count\":%llu,\"track_count\":%u,"
                    "\"bootable\":%s,\"volume_label\":\"%s\","
                    "\"system_id\":\"%s\",\"application_id\":\"%s\","
                    "\"capabilities\":{\"read\":%s,\"convert\":%s,"
                    "\"extract\":%s,\"write\":%s,\"edit\":%s}}\n",
                    json_escape(path).c_str(), minda_format_name(info.format),
                    static_cast<unsigned long long>(info.size_bytes),
                    info.sector_size,
                    static_cast<unsigned long long>(info.sector_count),
                    info.track_count, info.is_bootable ? "true" : "false",
                    json_escape(info.volume_label).c_str(),
                    json_escape(info.system_id).c_str(),
                    json_escape(info.application_id).c_str(),
                    (caps & MINDA_CAP_READ) ? "true" : "false",
                    (caps & MINDA_CAP_CONVERT) ? "true" : "false",
                    (caps & MINDA_CAP_EXTRACT) ? "true" : "false",
                    (caps & MINDA_CAP_WRITE) ? "true" : "false",
                    (caps & MINDA_CAP_EDIT) ? "true" : "false");
    } else {
        std::printf("path        : %s\n", path.c_str());
        std::printf("format      : %s\n", minda_format_name(info.format));
        std::printf("size        : %s (%llu bytes)\n",
                    human_size(info.size_bytes).c_str(),
                    static_cast<unsigned long long>(info.size_bytes));
        std::printf("sector size : %u\n", info.sector_size);
        std::printf("sectors     : %llu\n",
                    static_cast<unsigned long long>(info.sector_count));
        std::printf("tracks      : %u\n", info.track_count);
        std::printf("bootable    : %s\n", info.is_bootable ? "yes" : "no");
        if (info.volume_label[0] != '\0') {
            std::printf("label       : %s\n", info.volume_label);
        }
        std::printf("read        : %s\n", (caps & MINDA_CAP_READ) ? "yes" : "no");
        std::printf("convert     : %s\n", (caps & MINDA_CAP_CONVERT) ? "yes" : "no");
        std::printf("extract     : %s\n", (caps & MINDA_CAP_EXTRACT) ? "yes" : "no");
        std::printf("write       : %s\n", (caps & MINDA_CAP_WRITE) ? "yes" : "no");
        std::printf("edit        : %s\n", (caps & MINDA_CAP_EDIT) ? "yes" : "no");
    }
    return kExitOk;
}

struct EntrySink {
    std::vector<minda_entry_t> entries;
};

minda_status_t collect_entry(const minda_entry_t *entry, void *user)
{
    static_cast<EntrySink *>(user)->entries.push_back(*entry);
    return MINDA_OK;
}

int cmd_list(const GlobalOptions &g, const std::string &path)
{
    minda_list_options_t opts = minda_list_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    EntrySink sink;
    minda_status_t st = minda_list_contents(path.c_str(), &opts, &collect_entry,
                                            &sink, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"path\":\"%s\",\"count\":%zu,\"entries\":[",
                    json_escape(path).c_str(), sink.entries.size());
        bool first = true;
        for (const minda_entry_t &e : sink.entries) {
            std::printf("%s{\"path\":\"%s\",\"size\":%llu,\"dir\":%s,"
                        "\"hidden\":%s,\"executable\":%s}",
                        first ? "" : ",", json_escape(e.path).c_str(),
                        static_cast<unsigned long long>(e.size),
                        (e.flags & MINDA_ENTRY_DIR) ? "true" : "false",
                        (e.flags & MINDA_ENTRY_HIDDEN) ? "true" : "false",
                        (e.flags & MINDA_ENTRY_EXECUTABLE) ? "true" : "false");
            first = false;
        }
        std::printf("]}\n");
    } else {
        for (const minda_entry_t &e : sink.entries) {
            std::printf("%c %10llu  %s\n",
                        (e.flags & MINDA_ENTRY_DIR) ? 'd' : '-',
                        static_cast<unsigned long long>(e.size), e.path);
        }
    }
    return kExitOk;
}

int cmd_extract(const GlobalOptions &g, const std::string &src,
                const std::string &dir)
{
    minda_extract_options_t opts = minda_extract_options_default();
    opts.overwrite = g.overwrite ? 1 : 0;
    opts.track_index = g.track;

    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st =
        minda_extract_image(src.c_str(), dir.c_str(), &opts, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"src\":\"%s\",\"dest\":\"%s\"}\n",
                    json_escape(src).c_str(), json_escape(dir).c_str());
    } else {
        std::printf("extracted %s -> %s\n", src.c_str(), dir.c_str());
    }
    return kExitOk;
}

int cmd_convert(const GlobalOptions &g, const std::string &src,
                const std::string &dst)
{
    minda_convert_options_t opts = minda_convert_options_default();
    opts.overwrite = g.overwrite ? 1 : 0;
    opts.track_index = g.track;

    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st =
        minda_convert_to_iso(src.c_str(), dst.c_str(), &opts, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"src\":\"%s\",\"output\":\"%s\"}\n",
                    json_escape(src).c_str(), json_escape(dst).c_str());
    } else {
        std::printf("converted %s -> %s\n", src.c_str(), dst.c_str());
    }
    return kExitOk;
}

int cmd_add(const GlobalOptions &g, const std::string &iso,
            const std::string &host, const std::string &image_path)
{
    minda_edit_options_t opts = minda_edit_options_default();
    opts.overwrite_existing_entry = g.overwrite ? 1 : 0;

    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = minda_add_file(iso.c_str(), host.c_str(),
                                       image_path.c_str(), &opts, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"iso\":\"%s\",\"host\":\"%s\","
                    "\"path\":\"%s\"}\n",
                    json_escape(iso).c_str(), json_escape(host).c_str(),
                    json_escape(image_path).c_str());
    } else {
        std::printf("added %s -> %s:%s\n", host.c_str(), iso.c_str(),
                    image_path.c_str());
    }
    return kExitOk;
}

int cmd_remove(const GlobalOptions &g, const std::string &iso,
               const std::string &image_path)
{
    minda_edit_options_t opts = minda_edit_options_default();
    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st =
        minda_remove_file(iso.c_str(), image_path.c_str(), &opts, &err);
    if (st != MINDA_OK) {
        report_error(err, g.json);
        return kExitError;
    }
    if (g.json) {
        std::printf("{\"ok\":true,\"iso\":\"%s\",\"path\":\"%s\"}\n",
                    json_escape(iso).c_str(), json_escape(image_path).c_str());
    } else {
        std::printf("removed %s from %s\n", image_path.c_str(), iso.c_str());
    }
    return kExitOk;
}

} // namespace

int main(int argc, char **argv)
{
    GlobalOptions global;
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--json") {
            global.json = true;
        } else if (arg == "--overwrite") {
            global.overwrite = true;
        } else if (arg == "--track") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "mindaiso: --track needs a value\n");
                return kExitUsage;
            }
            global.track = std::atoi(argv[++i]);
        } else {
            args.emplace_back(arg);
        }
    }

    if (args.empty() || args[0] == "help" || args[0] == "--help" ||
        args[0] == "-h") {
        print_usage();
        return (args.empty()) ? kExitUsage : kExitOk;
    }

    const std::string &cmd = args[0];
    const auto need = [&args](std::size_t n) { return args.size() >= n; };

    if (cmd == "version") {
        return cmd_version(global);
    }
    if (cmd == "detect") {
        if (!need(2)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_detect(global, args[1]);
    }
    if (cmd == "info") {
        if (!need(2)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_info(global, args[1]);
    }
    if (cmd == "list") {
        if (!need(2)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_list(global, args[1]);
    }
    if (cmd == "extract") {
        if (!need(3)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_extract(global, args[1], args[2]);
    }
    if (cmd == "convert") {
        if (!need(3)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_convert(global, args[1], args[2]);
    }
    if (cmd == "add") {
        if (!need(4)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_add(global, args[1], args[2], args[3]);
    }
    if (cmd == "remove") {
        if (!need(3)) {
            print_usage();
            return kExitUsage;
        }
        return cmd_remove(global, args[1], args[2]);
    }

    std::fprintf(stderr, "mindaiso: unknown command '%s'\n", cmd.c_str());
    print_usage();
    return kExitUsage;
}
