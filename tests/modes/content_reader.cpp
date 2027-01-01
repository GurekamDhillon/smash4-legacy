// Read-only test adapter to the runtime's base and update view.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/files/content.h"
#include <sstream>

#ifdef _WIN32
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C"
#endif

namespace {
bool mounted = false;

int lookup(const char* path) {
    if (!mounted || !path) return -1;
    std::istringstream input(path);
    std::string part;
    int at = content::find(0, "content");
    while (std::getline(input, part, '/')) {
        if (part.empty() || part == "." || part == ".." || part.find('\\') != std::string::npos) return -1;
        at = content::find(at, part);
        if (at < 0) return -1;
    }
    return at < 0 || content::node(at).dir ? -1 : at;
}
}

EXPORT int audit_open(const char* archive) {
    std::string problem;
    if (!archive || mounted) return 0;
    mounted = content::open(archive, problem);
    return mounted;
}

EXPORT void audit_close() {
    content::close();
    mounted = false;
}

EXPORT int64_t audit_size(const char* path) {
    const int at = lookup(path);
    return at < 0 ? -1 : static_cast<int64_t>(content::node(at).size);
}

EXPORT int audit_read(const char* path, uint64_t offset, void* dst, uint32_t bytes) {
    const int at = lookup(path);
    if (at < 0 || !dst) return 0;
    const uint64_t size = content::node(at).size;
    if (offset > size || bytes > size - offset) return 0;
    return !bytes || content::read(at, offset, dst, bytes);
}
