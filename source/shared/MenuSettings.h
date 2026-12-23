#pragma once

// Shared adjacent DAT storage. Legacy files contain only the first FPS DWORD;
// version 1 adds shadow and cubemap scales; version 2 adds texture detail;
// version 3 adds anisotropic filtering; version 4 adds shadow cascades; version 5
// adds the draw distance; version 8 adds full textures. Versions 6 (full textures and mip
// bias) and 7 (one texture quality: Native, Enhanced or Ultra Enhanced), written only by
// test builds of 2026-11-18 and 2026-11-19, are read: version 6's full textures share
// version 8's offset (its mip bias is dropped), and version 7's Enhanced and Ultra Enhanced
// become full textures with 16x filtering. Older files load without full textures. Full
// textures left the Advanced Graphics menu on 2026-11-19 (the game's Ultra textures look the
// same); the value stays in the file unread.
namespace MenuSettings
{
struct Values { DWORD fps = 0, shadow = 4, cubemap = 1, textureDetail = 0, anisotropy = 0, cascades = 0, drawDistance = 100,
    textures = 0; };
enum class Field { Fps, Shadow, Cubemap, TextureDetail, Anisotropy, Cascades, DrawDistance, Textures };
struct DiskValues { DWORD fps, signature, version, shadow, cubemap; };
struct DiskValuesV2 { DiskValues base; DWORD textureDetail; };
struct DiskValuesV3 { DiskValues base; DWORD textureDetail, anisotropy; };
struct DiskValuesV4 { DiskValues base; DWORD textureDetail, anisotropy, cascades; };
struct DiskValuesV5 { DiskValues base; DWORD textureDetail, anisotropy, cascades, drawDistance; };
struct DiskValuesV6 { DiskValues base; DWORD textureDetail, anisotropy, cascades, drawDistance, fullTextures, mipBias; };
struct DiskValuesV7 { DiskValues base; DWORD textureDetail, anisotropy, cascades, drawDistance, textureQuality; };
struct DiskValuesV8 { DiskValues base; DWORD textureDetail, anisotropy, cascades, drawDistance, textures; }; // version 7's size
constexpr DWORD kSignature = 0x30343253, kVersion = 1, kVersion2 = 2, kVersion3 = 3, kVersion4 = 4, kVersion5 = 5, kVersion6 = 6,
    kVersion7 = 7, kVersion8 = 8;
static_assert(sizeof(DiskValues) == 20 && sizeof(DiskValuesV2) == 24 && sizeof(DiskValuesV3) == 28 &&
    sizeof(DiskValuesV4) == 32 && sizeof(DiskValuesV5) == 36 && sizeof(DiskValuesV6) == 44 && sizeof(DiskValuesV7) == 40 &&
    sizeof(DiskValuesV8) == 40);
static std::mutex fileMutex;
static std::atomic<unsigned> temporaryId{0};
static bool ValidScale(DWORD value) { return value == 1 || value == 2 || value == 4; }
// Texture detail: 0 Standard, 1 High, 2 Ultra. Retired from the Advanced Graphics menu
// (2026-10-31); kept so the DAT layout and stored values survive.
static bool ValidTextureDetail(DWORD value) { return value <= 2; }
// Anisotropic filtering: 0 the game's own levels, 16 forced 16x (AnisotropicFiltering.h).
static bool ValidAnisotropy(DWORD value) { return value == 0 || value == 16; }
// Shadow cascades: 0 the game's radii, 1 Balanced (ShadowCascades.h).
static bool ValidCascades(DWORD value) { return value <= 1; }
// Draw distance in percent of the game's own (DrawDistance.h): 100, 150, 200, 300 or 400.
static bool ValidDrawDistance(DWORD value)
{
    return value == 100 || value == 150 || value == 200 || value == 300 || value == 400;
}
// Full textures: 0 the game's streaming, 1 every texture at full resolution. Retired from the
// Advanced Graphics menu (2026-11-19); kept so the DAT layout and stored values survive.
static bool ValidTextures(DWORD value) { return value <= 1; }
// What a read found. Only Stored fills in the values; the others leave the defaults.
// Unreadable: the file is there but could not be read (last error says why). Newer: written
// by a later version of this format. Damaged: not a settings record.
enum class Found { Stored, Absent, Damaged, Newer, Unreadable };
static Found ReadOnce(const std::wstring& path, Values* values, bool* extended)
{
    *values = {}; *extended = false;
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Found::Absent : Found::Unreadable;
    }
    // The largest layout; versions 7 and 8 end at version 6's full textures.
    DiskValuesV6 stored{}; DiskValues& disk = stored.base; DWORD read = 0, wanted = 0; LARGE_INTEGER size{};
    bool complete = GetFileSizeEx(file, &size) != FALSE;
    if (complete)
    {
        wanted = size.QuadPart < LONGLONG(sizeof(stored)) ? DWORD(size.QuadPart) : DWORD(sizeof(stored));
        complete = ReadFile(file, &stored, wanted, &read, nullptr) != FALSE;
    }
    const DWORD error = complete ? DWORD(ERROR_HANDLE_EOF) : GetLastError();
    CloseHandle(file);
    if (!complete || read != wanted) { SetLastError(error); return Found::Unreadable; }
    if (size.QuadPart >= LONGLONG(sizeof(DiskValues)) && disk.signature == kSignature && disk.version > kVersion8) return Found::Newer;
    const bool ok = size.QuadPart == sizeof(DWORD) || size.QuadPart == sizeof(DiskValues) || size.QuadPart == sizeof(DiskValuesV2) ||
        size.QuadPart == sizeof(DiskValuesV3) || size.QuadPart == sizeof(DiskValuesV4) ||
        size.QuadPart == sizeof(DiskValuesV5) || size.QuadPart == sizeof(DiskValuesV6) || size.QuadPart == sizeof(DiskValuesV8);
    const bool v1 = size.QuadPart == sizeof(DiskValues), v2 = size.QuadPart == sizeof(DiskValuesV2),
        v3 = size.QuadPart == sizeof(DiskValuesV3), v4 = size.QuadPart == sizeof(DiskValuesV4),
        v5 = size.QuadPart == sizeof(DiskValuesV5), v6 = size.QuadPart == sizeof(DiskValuesV6),
        v7 = size.QuadPart == sizeof(DiskValuesV7) && disk.version == kVersion7,
        v8 = size.QuadPart == sizeof(DiskValuesV8) && disk.version == kVersion8;
    if (!ok || ((v1 || v2 || v3 || v4 || v5 || v6 || size.QuadPart == sizeof(DiskValuesV8)) && (disk.signature != kSignature ||
        (size.QuadPart == sizeof(DiskValuesV8) ? !v7 && !v8 :
         disk.version != (v6 ? kVersion6 : v5 ? kVersion5 : v4 ? kVersion4 : v3 ? kVersion3 : v2 ? kVersion2 : kVersion)))))
        return Found::Damaged;
    values->fps = disk.fps >= 2 && disk.fps <= 1000 ? disk.fps : 0;
    *extended = v1 || v2 || v3 || v4 || v5 || v6 || v7 || v8;
    if (*extended)
    {
        values->shadow = ValidScale(disk.shadow) ? disk.shadow : 1;
        values->cubemap = ValidScale(disk.cubemap) ? disk.cubemap : 1;
    }
    if (v2 || v3 || v4 || v5 || v6 || v7 || v8) values->textureDetail = ValidTextureDetail(stored.textureDetail) ? stored.textureDetail : 0;
    if (v3 || v4 || v5 || v6 || v7 || v8) values->anisotropy = ValidAnisotropy(stored.anisotropy) ? stored.anisotropy : 0;
    if (v4 || v5 || v6 || v7 || v8) values->cascades = ValidCascades(stored.cascades) ? stored.cascades : 0;
    if (v5 || v6 || v7 || v8) values->drawDistance = ValidDrawDistance(stored.drawDistance) ? stored.drawDistance : 100;
    if (v6 || v8) values->textures = ValidTextures(stored.fullTextures) ? stored.fullTextures : 0;
    if (v7) // its texture quality decided both; the stored anisotropy went unread
    {
        const bool enhanced = stored.fullTextures == 1 || stored.fullTextures == 2;
        values->textures = enhanced ? 1 : 0; values->anisotropy = enhanced ? 16 : 0;
    }
    return Found::Stored;
}
static Found Read(const std::wstring& path, Values* values, bool* extended)
{
    // Another program (a scanner, a backup) can hold the file for a moment: Write's bound,
    // seven attempts and at most 63 ms of waits.
    for (unsigned attempt = 0;; ++attempt)
    {
        const Found found = ReadOnce(path, values, extended);
        const DWORD error = found == Found::Unreadable ? GetLastError() : DWORD(ERROR_SUCCESS);
        if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION) || attempt == 6)
            return found;
        Sleep(1u << attempt);
    }
}
static Values Load(const std::wstring& path)
{
    std::lock_guard<std::mutex> lock(fileMutex);
    Values values; bool extended; Read(path, &values, &extended); return values;
}
static bool Write(const std::wstring& path, const Values& values)
{
    const DiskValuesV8 disk{{values.fps, kSignature, kVersion8, values.shadow, values.cubemap}, values.textureDetail,
        values.anisotropy, values.cascades, values.drawDistance, values.textures};
    const std::wstring temporary = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) +
        L"." + std::to_wstring(temporaryId.fetch_add(1));
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool wrote = WriteFile(file, &disk, sizeof(disk), &written, nullptr) != FALSE;
    DWORD error = wrote ? ERROR_SUCCESS : GetLastError();
    if (wrote && written != sizeof(disk)) error = ERROR_WRITE_FAULT;
    if (error == ERROR_SUCCESS && !FlushFileBuffers(file)) error = GetLastError();
    const bool closed = CloseHandle(file) != FALSE;
    if (!closed && error == ERROR_SUCCESS) error = GetLastError();
    if (error == ERROR_SUCCESS)
    {
        // Bound transient replacement denials without repeating the read/modify/write
        // or changing the destination: seven attempts, at most 63 ms of waits.
        for (unsigned attempt = 0; attempt != 7; ++attempt)
        {
            if (MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
            error = GetLastError();
            if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) || attempt == 6)
                break;
            Sleep(1u << attempt);
        }
    }
    DeleteFileW(temporary.c_str());
    SetLastError(error);
    return false;
}
static bool Save(const std::wstring& path, Field field, unsigned value)
{
    if (field == Field::Fps ? value < 2 || value > 1000 : field == Field::TextureDetail ? !ValidTextureDetail(value) :
        field == Field::Anisotropy ? !ValidAnisotropy(value) : field == Field::Cascades ? !ValidCascades(value) :
        field == Field::DrawDistance ? !ValidDrawDistance(value) : field == Field::Textures ? !ValidTextures(value) :
        !ValidScale(value)) return false;
    std::lock_guard<std::mutex> lock(fileMutex);
    // The other fields come from the file: when it cannot be read, or is a later version's,
    // the save fails and leaves it alone instead of replacing them with defaults.
    Values values; bool extended;
    const Found found = Read(path, &values, &extended);
    if (found == Found::Unreadable) return false;
    if (found == Found::Newer) { SetLastError(ERROR_REVISION_MISMATCH); return false; }
    switch (field)
    {
    case Field::Fps: values.fps = value; break;
    case Field::Shadow: values.shadow = value; break;
    case Field::Cubemap: values.cubemap = value; break;
    case Field::TextureDetail: values.textureDetail = value; break;
    case Field::Anisotropy: values.anisotropy = value; break;
    case Field::Cascades: values.cascades = value; break;
    case Field::DrawDistance: values.drawDistance = value; break;
    case Field::Textures: values.textures = value; break;
    }
    return Write(path, values);
}
} // namespace MenuSettings
