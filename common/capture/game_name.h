#pragma once
#include <string>
#include <string_view>
#include <algorithm>
namespace ce::capture_policy {
inline bool FiveMGame(std::string_view name) {
    if (!name.starts_with("fivem_")) return false;
    name.remove_prefix(6);
    if (name.starts_with("b")) {
        const auto split = name.find('_');
        if (split == name.npos || split < 2 || name.substr(1,split-1).find_first_not_of("0123456789") != name.npos)
            return false;
        name.remove_prefix(split+1);
    }
    return name == "gtaprocess.exe" || name == "gameprocess.exe";
}
inline std::string ReplayKey(std::string name) {
    for (auto& c : name) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    return FiveMGame(name) ? "fivem.exe" : name;
}
}
