// Secrets kept for settings.json. Windows: DPAPI-encrypted for the Windows user and stored as base64. Linux: in the Secret Service (the
// desktop's keyring: KWallet, GNOME Keyring), keyed by the app, the profile folder and the settings key, which then holds only a marker
#pragma once

#include <filesystem>
#include <string>

namespace Frontend
{

// [plain] protected, as the value to store under the settings key [name] of the profile [profileDir]; empty when that fails (DPAPI fails,
// or no Secret Service answers: the caller keeps the secret for the run only)
std::string ProtectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& plain);
// the other way; false when [stored] isn't one (another user's, damaged, or empty; Linux: no keyring item, or no Secret Service)
bool UnprotectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& stored, std::string& plain);
// the secret under [name] forgotten, for a caller that clears that settings key (Linux: the keyring item deleted; Windows: nothing, the
// settings value is all there is)
void ForgetSecret(const std::filesystem::path& profileDir, const std::string& name);

}
