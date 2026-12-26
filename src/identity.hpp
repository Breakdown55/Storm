// Shared identity for the desktop engine family. GPL-3.0
#pragma once
#include <string>

namespace storm {
inline constexpr char name[] = "Storm";

inline std::string hub_id(const char* version) {
    return std::string("id name=") + name + " version=" + version +
           " author=\"Storm project, based on Scan by Fabien Letouzey\"";
}

inline std::string usage() {
    return std::string("Usage: ") + name +
           " hub | best [seconds] [FEN] [threads] | perft [depth] [FEN]";
}
}
