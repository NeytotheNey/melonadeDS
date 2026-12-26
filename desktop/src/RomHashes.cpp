#include "MetadataSync.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

#include <algorithm>
#include <cstdio>

#include "Library.h"
#include "LibraryDb.h"
#include "RomFile.h"
#include "Settings.h"
#include "miniz/miniz.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

std::string Hex(const uint8_t* data, size_t size)
{
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < size; i++)
    {
        out += hex[data[i] >> 4];
        out += hex[data[i] & 15];
    }
    return out;
}

#ifndef _WIN32
// MD5 or SHA1 through OpenSSL's libcrypto on Linux
class Digest
{
public:
    explicit Digest(const EVP_MD* algorithm) : Ctx(EVP_MD_CTX_new())
    {
        if (Ctx && EVP_DigestInit_ex(Ctx, algorithm, nullptr) != 1)
        {
            EVP_MD_CTX_free(Ctx);
            Ctx = nullptr;
        }
    }
    ~Digest() { EVP_MD_CTX_free(Ctx); }
    void Add(const uint8_t* data, size_t size)
    {
        if (Ctx)
            EVP_DigestUpdate(Ctx, data, size);
    }
    std::string Finish()
    {
        uint8_t out[EVP_MAX_MD_SIZE];
        unsigned int length = 0;
        if (!Ctx || EVP_DigestFinal_ex(Ctx, out, &length) != 1)
            return "";
        return Hex(out, length);
    }

private:
    EVP_MD_CTX* Ctx;
};
#else
// MD5 or SHA1 through Windows' CNG (bcrypt, a system DLL)
class Digest
{
public:
    explicit Digest(LPCWSTR algorithm)
    {
        if (BCryptOpenAlgorithmProvider(&Alg, algorithm, nullptr, 0) != 0 || BCryptCreateHash(Alg, &Hash, nullptr, 0, nullptr, 0, 0) != 0)
            Hash = nullptr;
        DWORD got = 0;
        if (Alg)
            BCryptGetProperty(Alg, BCRYPT_HASH_LENGTH, (PUCHAR)&Length, sizeof(Length), &got, 0);
    }
    ~Digest()
    {
        if (Hash)
            BCryptDestroyHash(Hash);
        if (Alg)
            BCryptCloseAlgorithmProvider(Alg, 0);
    }
    void Add(const uint8_t* data, size_t size)
    {
        if (Hash)
            BCryptHashData(Hash, (PUCHAR)data, (ULONG)size, 0);
    }
    std::string Finish()
    {
        if (!Hash || Length == 0 || Length > 64)
            return "";
        uint8_t out[64];
        if (BCryptFinishHash(Hash, out, Length, 0) != 0)
            return "";
        return Hex(out, Length);
    }

private:
    BCRYPT_ALG_HANDLE Alg = nullptr;
    BCRYPT_HASH_HANDLE Hash = nullptr;
    DWORD Length = 0;
};
#endif

}

// Computes each ROM's CRC32, MD5 and SHA1 once; skips online-only files; stops between blocks.
void MetadataSync::HashRoms()
{
    std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
    std::vector<const LibraryEntry*> todo;
    {
        std::lock_guard guard(Data);
        std::set<int64_t> seen;
        for (const LibraryEntry& e : *entries)
        {
            if (e.State != LibraryEntry::kRead || e.Id <= 0 || !seen.insert(e.Id).second)
                continue;
            auto h = Hashes.find(e.Id);
            if (h == Hashes.end() || h->second.FileSize != e.FileSize || h->second.FileTime != e.FileTime)
                todo.push_back(&e);
        }
    }
    if (todo.empty())
        return;
    auto start = std::chrono::steady_clock::now();
    uint64_t bytes = 0;
    int done = 0;
    std::vector<uint8_t> buffer(1 << 20);
    for (const LibraryEntry* e : todo)
    {
        if (Aborted())
            return;
        SetActivity("Reading ROMs " + std::to_string(done + 1) + " of " + std::to_string(todo.size()));
        fs::path path = PathFromUtf8(e->Path);
        std::unique_ptr<RomData> data;
        std::string error;
        try
        {
            if (IsArchiveName(path))
            {
                ArchiveEntry entry;
                if (FindRomInArchive(path, entry, error))
                    data = OpenArchiveRom(path, entry, &Abort);
            }
            else
                data = OpenRomFile(path);
        }
        catch (const std::exception& x)
        {
            error = x.what();
        }
        if (!data)
        {
            fprintf(stderr, "metadata: can't read %s for its hashes%s%s\n", e->FileName.c_str(), error.empty() ? "" : ": ", error.c_str());
            continue;
        }
        uint32_t crc = MZ_CRC32_INIT;
#ifdef _WIN32
        Digest md5(BCRYPT_MD5_ALGORITHM), sha1(BCRYPT_SHA1_ALGORITHM);
#else
        Digest md5(EVP_md5()), sha1(EVP_sha1());
#endif
        uint64_t size = data->Size(), at = 0;
        bool ok = true;
        while (at < size)
        {
            if (Aborted())
                return;
            size_t n = data->Read(at, buffer.data(), (size_t)std::min<uint64_t>(buffer.size(), size - at));
            if (n == 0)
            {
                ok = false;
                break;
            }
            crc = (uint32_t)mz_crc32(crc, buffer.data(), n);
            md5.Add(buffer.data(), n);
            sha1.Add(buffer.data(), n);
            at += n;
        }
        if (!ok || data->Failed())
        {
            fprintf(stderr, "metadata: reading %s for its hashes failed\n", e->FileName.c_str());
            continue;
        }
        char crcText[16];
        snprintf(crcText, sizeof(crcText), "%08x", crc);
        LibraryDb::RomHashRow row {e->Id, e->FileSize, e->FileTime, crcText, md5.Finish(), sha1.Finish()};
        bool stored = Db->StoreRomHashes(row);
        {
            std::lock_guard guard(Data);
            Hashes[e->Id] = {row.Crc32, row.Md5, row.Sha1, row.FileSize, row.FileTime};
        }
        printf("metadata: %s: crc32 %s, md5 %s, sha1 %s%s\n", e->FileName.c_str(), row.Crc32.c_str(), row.Md5.c_str(), row.Sha1.c_str(),
            stored ? "" : " (not stored: the file changed or the database is busy)");
        bytes += size;
        done++;
        Publish(false);
    }
    printf("metadata: hashed %d ROMs (%.0f MB) in %.1f s\n", done, bytes / 1048576.0,
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    fflush(stdout);
}

}
