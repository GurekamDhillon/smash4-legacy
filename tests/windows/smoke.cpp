// Compile against the Windows SDK, link an OS call and exercise the C++ runtime.
#include <windows.h>
#include <bit>
#include <iostream>

static_assert(sizeof(void*) == 8);
static_assert(std::popcount(0x55u) == 4);

int main() {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    if (info.dwPageSize == 0) return 1;
    std::cout << "PASS: Clang " << __clang_version__
              << ", C++20 and Windows SDK (x64)\n";
    return 0;
}
