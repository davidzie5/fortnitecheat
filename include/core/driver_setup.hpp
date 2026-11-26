#pragma once
#include <string>

namespace driver_setup {

/// @brief Make the ACE-ADVT device available on this machine.
///
/// Order:
///   1. If the service/device already works, return true immediately.
///   2. Otherwise extract the WHQL-signed sys embedded in this exe into
///      %ProgramData%\FNware\ACE-ADVT.sys.
///   3. Register a kernel service ("ADVTKernel") pointing there and start it.
///   4. Wait for \\.\Global\ACE-ADVT to open.
///
/// Requires elevation (the manifest already asks for it). On a machine with
/// HVCI/VBS enabled the driver may be blocked; lastError() says so.
bool ensure();

bool deviceOpen();
const std::string& lastError();
const std::string& installPath();

} // namespace driver_setup
