#include "Secret.h"

#ifndef _WIN32
#include <libsecret/secret.h>

#include <cstdio>
#include <mutex>

// Linux: the Secret Service through libsecret. The item's attributes are the schema's name (the app), the profile folder and the settings
// key, so each --profile folder keeps its own secrets as each profile's settings.json does on Windows; the settings key holds kStoredMarker
namespace Frontend
{

namespace
{

const char kStoredMarker[] = "secret-service";

const SecretSchema* Schema()
{
    static const SecretSchema schema = {
        "io.github.neytotheney.melonadeds.Desktop", SECRET_SCHEMA_NONE,
        {
            {"profile", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {"key", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
        },
    };
    return &schema;
}

// the profile folder as one path whatever way --profile named it
std::string ProfileKey(const std::filesystem::path& profileDir)
{
    std::error_code ec;
    std::filesystem::path full = std::filesystem::weakly_canonical(profileDir, ec);
    return (ec ? std::filesystem::absolute(profileDir, ec) : full).native();
}

// a failed call: said once a run, since every secret then stays for the run only
void Failed(GError* error)
{
    static std::once_flag once;
    std::call_once(once, [error]
    {
        fprintf(stderr, "secret: the Secret Service didn't answer (%s); saved logins and keys are kept for this run only\n",
            error ? error->message : "no reason given");
    });
    if (error)
        g_error_free(error);
}

}

std::string ProtectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& plain)
{
    GError* error = nullptr;
    std::string label = "melonadeDS " + name;
    if (!secret_password_store_sync(Schema(), SECRET_COLLECTION_DEFAULT, label.c_str(), plain.c_str(), nullptr, &error,
            "profile", ProfileKey(profileDir).c_str(), "key", name.c_str(), nullptr))
    {
        Failed(error);
        return "";
    }
    return kStoredMarker;
}

bool UnprotectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& stored, std::string& plain)
{
    plain.clear();
    if (stored != kStoredMarker)
        return false;
    GError* error = nullptr;
    gchar* secret = secret_password_lookup_sync(Schema(), nullptr, &error, "profile", ProfileKey(profileDir).c_str(), "key", name.c_str(), nullptr);
    if (error)
    {
        Failed(error);
        return false;
    }
    if (!secret)
        return false;
    plain = secret;
    secret_password_free(secret);
    return true;
}

void ForgetSecret(const std::filesystem::path& profileDir, const std::string& name)
{
    GError* error = nullptr;
    secret_password_clear_sync(Schema(), nullptr, &error, "profile", ProfileKey(profileDir).c_str(), "key", name.c_str(), nullptr);
    if (error)
        Failed(error);
}

}
#else
#include <windows.h>
#include <wincrypt.h>

#include <vector>

namespace Frontend
{

namespace
{

// mixed into the encryption, so another program's DPAPI blob for the same user can't stand in for ours
const char kEntropy[] = "melonadeDS desktop: RetroAchievements Web API key";

DATA_BLOB Entropy()
{
    DATA_BLOB blob;
    blob.pbData = (BYTE*)kEntropy;
    blob.cbData = sizeof(kEntropy) - 1;
    return blob;
}

}

std::string ProtectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& plain)
{
    DATA_BLOB in {(DWORD)plain.size(), (BYTE*)plain.data()}, out {}, entropy = Entropy();
    if (!CryptProtectData(&in, L"melonadeDS", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return "";
    DWORD chars = 0;
    std::string text;
    if (CryptBinaryToStringA(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars))
    {
        text.resize(chars);
        if (CryptBinaryToStringA(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text.data(), &chars))
            text.resize(chars);
        else
            text.clear();
    }
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return text;
}

bool UnprotectSecret(const std::filesystem::path& profileDir, const std::string& name, const std::string& stored, std::string& plain)
{
    plain.clear();
    if (stored.empty())
        return false;
    DWORD bytes = 0;
    if (!CryptStringToBinaryA(stored.c_str(), (DWORD)stored.size(), CRYPT_STRING_BASE64, nullptr, &bytes, nullptr, nullptr))
        return false;
    std::vector<BYTE> blob(bytes);
    if (!CryptStringToBinaryA(stored.c_str(), (DWORD)stored.size(), CRYPT_STRING_BASE64, blob.data(), &bytes, nullptr, nullptr))
        return false;
    DATA_BLOB in {bytes, blob.data()}, out {}, entropy = Entropy();
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    plain.assign((const char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

void ForgetSecret(const std::filesystem::path& profileDir, const std::string& name) {}

}
#endif

