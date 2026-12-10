// Secrets in settings.json are DPAPI-encrypted for the Windows user and stored as base64.
#pragma once

#include <string>

namespace Frontend
{

// [plain] encrypted, as base64; empty when DPAPI fails
std::string ProtectSecret(const std::string& plain);
// the other way; false when [stored] isn't one (another user's, damaged, or empty)
bool UnprotectSecret(const std::string& stored, std::string& plain);

}
