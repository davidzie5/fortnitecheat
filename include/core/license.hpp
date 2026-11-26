/**
 * @file license.hpp
 * @brief Startup license gate for fnware.exe.
 *
 * Online validation is authoritative: the server decides active / revoked /
 * expired. A successful online check is cached for a short offline grace
 * period so a licensed user can launch without a connection.
 */
#pragma once
#include <cstdint>
#include <string>

#ifndef ADVT_DEPLOY_SECRET
#define ADVT_DEPLOY_SECRET "REPLACE-WITH-YOUR-DEPLOY-SECRET"
#endif

namespace fnlic {

inline constexpr const char* kDevKey = "%%##$$";
inline constexpr const char* kDefaultEndpoint = "http://127.0.0.1:8787";

struct Status {
    bool active = false;
    int  tier = 0;              ///< 1 standard, 2 pro, 3 dev/test
    uint64_t expires = 0;
    std::string message;
    bool authoritative = false;
};

const Status& status();
bool active();

/// @brief True on the operator's machine (machine fingerprint or owner token).
///        The gate skips the key prompt entirely for this machine.
bool is_owner();

/// @brief Load endpoint + cached activation. Call once before the gate.
void init();

const std::string& endpoint();
void set_endpoint(const std::string& url);
const std::string& cached_key();   ///< prefill only; never auto-grants

/// @brief Validate a key. Uses the server when reachable, offline fallback
///        otherwise. Updates status() on both success and failure.
bool activate(const std::string& key, const std::string& server);

/// @brief Pure offline verification (HMAC with the compiled-in secret).
bool verify_offline(const std::string& key, Status& out);

void save_cache();
void clear_cache();

} // namespace fnlic
