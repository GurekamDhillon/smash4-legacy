// SPDX-License-Identifier: GPL-3.0-or-later
// What every menu screen shares.
#pragma once
#include "menu_pads.h"
#include "../../net/session_types.h"
#include <string>
#include <vector>

namespace presentation {
using Profile = mu_net::GameplayProfile;
enum class Event { None, Preview, Confirm, Cancel, Back };
using Events = std::array<Event, PORTS>;    // one per port
inline constexpr char SHARED_RULES_NAME[] = "rules"; // reserved for settings shared by both seats

// Catalog entries are found by ID, never by their place. Gives the place, or -1.
template<class T> int find_id(const std::vector<T>& list, const std::string& id) {
    for (int i = 0; i < int(list.size()); ++i) if (list[i].id == id) return i;
    return -1;
}
template<class T> bool distinct_ids(const std::vector<T>& list) {
    for (int i = 0; i < int(list.size()); ++i)
        if (list[i].id.empty() || find_id(list, list[i].id) != i) return false;
    return true;
}
} // namespace presentation
