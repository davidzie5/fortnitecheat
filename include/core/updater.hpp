#pragma once
#include <cstddef>
#include <functional>
#include <string>

#include "build_version.hpp"

namespace updater {

inline constexpr const char* kVersion = kBuildVersion;

struct Info {
    bool available = false;
    std::string version;
    std::string notes;
    std::string filename;
    std::string sha256;
    size_t size = 0;
};

/// @brief Ask the authority whether a pushed update exists.
bool check(const std::string& endpoint, Info& out);

/// @brief Download to dest, verify SHA-256, report 0..1 progress.
bool download(const std::string& endpoint, const Info& info,
              const std::string& dest, const std::function<void(float)>& progress);

/// @brief Schedule replacement of the running exe, then restart it.
///        Caller should ExitProcess immediately afterwards.
void install(const std::string& downloadedExe);

} // namespace updater
