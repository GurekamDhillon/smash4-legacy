// SPDX-License-Identifier: GPL-3.0-or-later
// Query the compiled service table. No image is loaded and no game function runs.
#include "../../runtime/os/os.h"
#include <iostream>
#include <string>

int main() {
    std::string module, name;
    while (std::getline(std::cin, module)) {
        if (!std::getline(std::cin, name) || module.empty() || name.empty()) return 2;
        std::cout << int(os::written(module.c_str(), name.c_str())) << '\n';
    }
    return std::cin.bad() || !std::cout ? 1 : 0;
}
