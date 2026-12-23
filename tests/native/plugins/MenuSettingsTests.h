namespace MenuSettingsRegression
{
static bool RequireSave(const std::wstring& path, MenuSettings::Field field, unsigned value)
{
    fixtureReplacementError=ERROR_SUCCESS;
    SetLastError(ERROR_SUCCESS);
    const bool saved=MenuSettings::Save(path,field,value);
    const DWORD error=GetLastError();
    if(!saved)
        fprintf(stderr,"Menu fixture Save failed: field=%u value=%u lastError=%lu replacementError=%lu\n",
            static_cast<unsigned>(field),value,error,fixtureReplacementError);
    SetLastError(error);return saved;
}
static void Raw(const std::wstring& path, const void* data, DWORD size)
{
    HANDLE file = CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(file != INVALID_HANDLE_VALUE); DWORD written;
    assert(WriteFile(file,data,size,&written,nullptr) && written == size); assert(CloseHandle(file));
}
static void Check(const std::wstring& path, unsigned fps, unsigned shadow, unsigned cubemap)
{
    const auto saved = MenuSettings::Load(path);
    if (saved.fps != fps || saved.shadow != shadow || saved.cubemap != cubemap)
        fwprintf(stderr,L"DAT mismatch %ls: actual=%u/%u/%u expected=%u/%u/%u\n",path.c_str(),saved.fps,saved.shadow,saved.cubemap,fps,shadow,cubemap);
    assert(saved.fps == fps && saved.shadow == shadow && saved.cubemap == cubemap);
}
static void CheckReplacementPolicy(const std::wstring& path)
{
    using namespace MenuSettings;
    for(DWORD error : {DWORD(ERROR_ACCESS_DENIED),DWORD(ERROR_SHARING_VIOLATION),DWORD(ERROR_DISK_FULL)})
    {
        for(bool transient : {true,false})
        {
            if(error==ERROR_DISK_FULL && transient) continue;
            const DiskValues original{240,kSignature,kVersion,4,4};
            Raw(path,&original,sizeof(original));
            fixtureReplacementInjection=true;
            fixtureReplacementFailures=transient?2:100;
            fixtureReplacementAttempts=0;
            fixtureInjectedReplacementError=error;
            const bool saved=Save(path,Field::Fps,120);
            const DWORD saveError=GetLastError();
            const unsigned attempts=fixtureReplacementAttempts;
            fixtureReplacementInjection=false;
            fixtureReplacementFailures=fixtureReplacementAttempts=0;
            fixtureInjectedReplacementError=ERROR_SUCCESS;
            fixtureReplacementError=ERROR_SUCCESS;
            assert(saved==transient);
            assert(attempts==(transient?3u:error==ERROR_DISK_FULL?1u:7u));
            if(!saved) assert(saveError==error);
            Check(path,transient?120:240,4,4);
            if(!saved)
            {
                const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,
                    nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
                assert(file!=INVALID_HANDLE_VALUE);
                DiskValues actual{}; DWORD read=0; LARGE_INTEGER size{};
                assert(GetFileSizeEx(file,&size) && size.QuadPart==sizeof(original));
                assert(ReadFile(file,&actual,sizeof(actual),&read,nullptr) && read==sizeof(actual));
                assert(CloseHandle(file));
                assert(memcmp(&actual,&original,sizeof(actual))==0);
            }
            assert(RequireSave(path,Field::Fps,60));
            Check(path,60,4,4);
        }
    }
}
static std::vector<BYTE> Bytes(const std::wstring& path)
{
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(file!=INVALID_HANDLE_VALUE);
    std::vector<BYTE> bytes(256); DWORD read=0;
    assert(ReadFile(file,bytes.data(),DWORD(bytes.size()),&read,nullptr) && read<bytes.size()); assert(CloseHandle(file));
    bytes.resize(read); return bytes;
}
// Saving one field reads the others from the file first. A file that is there but cannot be
// read must never be replaced by defaults (a DAT held for 5-40 ms lost every other setting).
static void CheckUnreadable(const std::wstring& path)
{
    using namespace MenuSettings;
    const DiskValuesV8 original{{240,kSignature,kVersion8,2,2},1,16,1,300,1};
    const auto kept=[&](unsigned cubemap)
    {
        const auto v=Load(path);
        return v.fps==240 && v.shadow==2 && v.cubemap==cubemap && v.textureDetail==1 && v.anisotropy==16 &&
            v.cascades==1 && v.drawDistance==300 && v.textures==1;
    };
    struct Case { DWORD error; unsigned failures, attempts; bool saved; };
    for(const Case& test : {Case{ERROR_SHARING_VIOLATION,2,3,true},Case{ERROR_ACCESS_DENIED,6,7,true},
        Case{ERROR_SHARING_VIOLATION,100,7,false},Case{ERROR_NOT_READY,100,1,false}})
    {
        Raw(path,&original,sizeof(original)); const auto before=Bytes(path);
        const auto hold=[&] { fixtureOpenError=test.error; fixtureOpenFailures=test.failures; fixtureOpenAttempts=0; };
        const auto release=[&] { fixtureOpenError=ERROR_SUCCESS; fixtureOpenFailures=0; };
        hold(); const bool saved=Save(path,Field::Cubemap,4); const DWORD error=GetLastError();
        const unsigned saveAttempts=fixtureOpenAttempts; release();
        assert(saved==test.saved && saveAttempts==test.attempts);
        if(saved) assert(kept(4));
        else assert(error==test.error && Bytes(path)==before && kept(2));
        hold(); const auto loaded=Load(path); const unsigned loadAttempts=fixtureOpenAttempts; release();
        assert(loadAttempts==test.attempts && loaded.fps==(test.saved?240u:0u) && loaded.drawDistance==(test.saved?300u:100u));
    }
    // A real exclusive handle: the save fails and the file keeps every byte.
    {
        Raw(path,&original,sizeof(original)); const auto before=Bytes(path);
        const HANDLE held=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        assert(held!=INVALID_HANDLE_VALUE); const bool saved=Save(path,Field::Cubemap,4); const DWORD error=GetLastError();
        assert(CloseHandle(held)); assert(!saved && error==ERROR_SHARING_VIOLATION && Bytes(path)==before);
    }
    // A later version's file is not rewritten in this version's layout, whatever its size.
    struct Later { DiskValuesV8 known; DWORD added[8]; } later{original,{7,8,9,10,11,12,13,14}};
    later.known.base.version=kVersion8+1;
    for(DWORD size : {DWORD(sizeof(DiskValuesV8)),DWORD(sizeof(DiskValuesV8)+4),DWORD(sizeof(later))})
    {
        Raw(path,&later,size); const auto before=Bytes(path);
        const bool saved=Save(path,Field::Cubemap,4); const DWORD error=GetLastError();
        assert(!saved && error==ERROR_REVISION_MISMATCH && Bytes(path)==before);
        Check(path,0,4,1);
    }
    // Damaged records hold nothing to keep, and a missing file has no settings yet: both save.
    for(DWORD size : {0u,3u,19u,33u})
    { Raw(path,&original,size); assert(RequireSave(path,Field::Cubemap,4)); Check(path,0,4,4); }
    assert(DeleteFileW(path.c_str())); assert(RequireSave(path,Field::Cubemap,4)); Check(path,0,4,4);
}
static void Run()
{
    using namespace MenuSettings;
    wchar_t directory[MAX_PATH]{}, name[MAX_PATH]{};
    assert(GetTempPathW(MAX_PATH,directory) && GetTempFileNameW(directory,L"dat",0,name));
    const std::wstring path = name;
    CheckReplacementPolicy(path);
    CheckUnreadable(path);
    const DWORD empty=0; Raw(path,&empty,0);
    Check(path,0,4,1); // Empty or missing storage has no custom FPS target.
    const DWORD legacy = 240; Raw(path,&legacy,sizeof(legacy));
    Check(path,240,4,1);
    assert(RequireSave(path,Field::Fps,120)); Check(path,120,4,1);
    Raw(path,&legacy,sizeof(legacy));
    // Saving a field upgrades the legacy FPS-only format without losing FPS.
    assert(RequireSave(path,Field::Shadow,2)); Check(path,240,2,1);
    assert(RequireSave(path,Field::Cubemap,4)); Check(path,240,2,4);
    for (unsigned scale : {1u,2u,4u})
    {
        assert(RequireSave(path,Field::Shadow,scale)); Check(path,240,scale,4);
        assert(RequireSave(path,Field::Fps,120)); Check(path,120,scale,4);
        assert(RequireSave(path,Field::Cubemap,scale)); Check(path,120,scale,scale);
        assert(RequireSave(path,Field::Fps,240)); Check(path,240,scale,scale);
        assert(RequireSave(path,Field::Cubemap,4));
    }
    for (unsigned invalid : {0u,3u,8u,16u,UINT_MAX})
    {
        assert(!Save(path,Field::Shadow,invalid) && !Save(path,Field::Cubemap,invalid));
        Check(path,240,4,4);
    }
    assert(!Save(path,Field::Fps,1) && !Save(path,Field::Fps,1001));
    // A sharing violation at replacement leaves every previously saved field intact.
    HANDLE locked = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    assert(locked != INVALID_HANDLE_VALUE);
    assert(!Save(path,Field::Shadow,2)); assert(CloseHandle(locked)); Check(path,240,4,4);
    DiskValues corrupt{120,kSignature,kVersion,8,16}; Raw(path,&corrupt,sizeof(corrupt));
    Check(path,120,1,1); // Invalid fields fall back independently.
    Raw(path,&corrupt,sizeof(corrupt)-1); Check(path,0,4,1);
    corrupt.version = kVersion+1; Raw(path,&corrupt,sizeof(corrupt)); Check(path,0,4,1);
    Raw(path,&legacy,sizeof(legacy)); assert(RequireSave(path,Field::Cubemap,2)); Check(path,240,4,2);
    // Version 3 adds anisotropic filtering (0 or 16); version 2 records load it as 0.
    const DiskValuesV2 textured{{240,kSignature,kVersion2,2,4},2}; Raw(path,&textured,sizeof(textured));
    assert(Load(path).textureDetail == 2 && Load(path).anisotropy == 0);
    assert(RequireSave(path,Field::Anisotropy,16)); Check(path,240,2,4);
    assert(Load(path).textureDetail == 2 && Load(path).anisotropy == 16);
    assert(!Save(path,Field::Anisotropy,8) && !Save(path,Field::Anisotropy,1) && Load(path).anisotropy == 16);
    assert(RequireSave(path,Field::TextureDetail,1) && Load(path).anisotropy == 16 && Load(path).textureDetail == 1);
    DiskValuesV3 future{{240,kSignature,kVersion3,2,4},1,8}; Raw(path,&future,sizeof(future));
    assert(Load(path).anisotropy == 0 && Load(path).textureDetail == 1); // Invalid level falls back alone.
    future.base.version = kVersion2; Raw(path,&future,sizeof(future)); Check(path,0,4,1); // Size and version must agree.
    // Version 4 adds shadow cascades (0 or 1); version 3 records load it as 0.
    future.base.version = kVersion3; future.anisotropy = 16; Raw(path,&future,sizeof(future));
    assert(Load(path).cascades == 0 && Load(path).anisotropy == 16);
    assert(RequireSave(path,Field::Cascades,1) && Load(path).cascades == 1 && Load(path).anisotropy == 16 && Load(path).textureDetail == 1);
    assert(!Save(path,Field::Cascades,2) && Load(path).cascades == 1);
    DiskValuesV4 cascaded{{240,kSignature,kVersion4,2,4},1,16,7}; Raw(path,&cascaded,sizeof(cascaded));
    assert(Load(path).cascades == 0 && Load(path).anisotropy == 16); // Invalid value falls back alone.
    // Version 5 adds the draw distance (100, 150, 200, 300 or 400 percent); version 4
    // records load it as 100, and saving one keeps every earlier field.
    cascaded.cascades = 1; Raw(path,&cascaded,sizeof(cascaded));
    assert(Load(path).drawDistance == 100 && Load(path).cascades == 1);
    for (unsigned percent : {150u,200u,300u,400u,100u})
    {
        assert(RequireSave(path,Field::DrawDistance,percent)); Check(path,240,2,4);
        const auto values = Load(path);
        assert(values.drawDistance == percent && values.cascades == 1 && values.anisotropy == 16 && values.textureDetail == 1);
    }
    assert(RequireSave(path,Field::DrawDistance,300));
    for (unsigned invalid : {0u,1u,2u,4u,99u,101u,201u,202u,203u,250u,401u,402u,500u,UINT_MAX})
        assert(!Save(path,Field::DrawDistance,invalid) && Load(path).drawDistance == 300);
    assert(RequireSave(path,Field::Fps,120) && Load(path).drawDistance == 300); // Other fields keep it.
    DiskValuesV5 distant{{240,kSignature,kVersion5,2,4},1,16,1,250}; Raw(path,&distant,sizeof(distant));
    assert(Load(path).drawDistance == 100 && Load(path).cascades == 1); // Invalid value falls back alone.
    distant.drawDistance = 400; distant.base.version = kVersion4; Raw(path,&distant,sizeof(distant));
    Check(path,0,4,1); // Size and version must agree.
    distant.base.version = kVersion5; Raw(path,&distant,sizeof(distant));
    assert(Load(path).drawDistance == 400 && Load(path).fps == 240);
    Raw(path,&legacy,sizeof(legacy)); assert(Load(path).drawDistance == 100);
    // Version 8 adds full textures (0 or 1; retired from the menu, still stored). Older records
    // load them as 0 and keep their anisotropic filtering; saving one keeps every earlier field.
    distant.base.version = kVersion5; Raw(path,&distant,sizeof(distant));
    assert(Load(path).textures == 0 && Load(path).anisotropy == 16 && Load(path).drawDistance == 400);
    assert(RequireSave(path,Field::Textures,1));
    {   const auto values = Load(path);
        assert(values.textures == 1 && values.anisotropy == 16 && values.drawDistance == 400 && values.cascades == 1 &&
            values.textureDetail == 1 && values.fps == 240); }
    for (unsigned invalid : {2u,3u,16u,UINT_MAX}) assert(!Save(path,Field::Textures,invalid) && Load(path).textures == 1);
    assert(RequireSave(path,Field::Anisotropy,0) && Load(path).textures == 1 && Load(path).anisotropy == 0); // Other fields keep it.
    {   HANDLE file = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr); LARGE_INTEGER size{};
        assert(file != INVALID_HANDLE_VALUE && GetFileSizeEx(file,&size) && size.QuadPart == sizeof(DiskValuesV8)); CloseHandle(file); }
    DiskValuesV8 sharp{{240,kSignature,kVersion8,2,4},1,16,1,400,5}; Raw(path,&sharp,sizeof(sharp));
    assert(Load(path).textures == 0 && Load(path).anisotropy == 16 && Load(path).drawDistance == 400); // Invalid value falls back alone.
    sharp.textures = 1; sharp.base.version = kVersion6; Raw(path,&sharp,sizeof(sharp));
    Check(path,0,4,1); // Size and version must agree.
    sharp.base.version = 9; Raw(path,&sharp,sizeof(sharp)); Check(path,0,4,1);
    sharp.base.version = kVersion8; Raw(path,&sharp,sizeof(sharp));
    assert(Load(path).textures == 1 && Load(path).fps == 240);
    // Version 7 (one texture quality, test builds of 2026-11-19, same size): Enhanced (1) and Ultra
    // Enhanced (2) become full textures with 16X, Native and invalid values neither, whatever the
    // stored anisotropy (it went unread).
    DiskValuesV7 graded{{240,kSignature,kVersion7,2,4},1,0,1,400,2}; Raw(path,&graded,sizeof(graded));
    assert(Load(path).textures == 1 && Load(path).anisotropy == 16 && Load(path).drawDistance == 400 && Load(path).cascades == 1);
    graded.textureQuality = 1; Raw(path,&graded,sizeof(graded)); assert(Load(path).textures == 1 && Load(path).anisotropy == 16);
    graded.anisotropy = 16;
    for (DWORD other : {0u,3u,16u}) { graded.textureQuality = other; Raw(path,&graded,sizeof(graded));
        assert(Load(path).textures == 0 && Load(path).anisotropy == 0 && Load(path).fps == 240); }
    graded.textureQuality = 2; Raw(path,&graded,sizeof(graded));
    assert(RequireSave(path,Field::Fps,120) && Load(path).textures == 1 && Load(path).anisotropy == 16 && Load(path).shadow == 2); // Rewritten as version 8.
    // Version 6 (full textures and mip bias, test builds of 2026-11-18): full textures and
    // anisotropic filtering as stored; the mip bias is dropped.
    DiskValuesV6 interim{{240,kSignature,kVersion6,1,1},0,16,0,100,1,2}; Raw(path,&interim,sizeof(interim));
    assert(Load(path).textures == 1 && Load(path).anisotropy == 16 && Load(path).shadow == 1 && Load(path).drawDistance == 100);
    interim.fullTextures = 0; interim.anisotropy = 0; Raw(path,&interim,sizeof(interim));
    assert(Load(path).textures == 0 && Load(path).anisotropy == 0);
    interim.fullTextures = 3; interim.anisotropy = 16; Raw(path,&interim,sizeof(interim));
    assert(Load(path).textures == 0 && Load(path).anisotropy == 16); // Invalid value falls back alone.
    interim.fullTextures = 1; Raw(path,&interim,sizeof(interim));
    assert(RequireSave(path,Field::Fps,120) && Load(path).textures == 1 && Load(path).anisotropy == 16 && Load(path).shadow == 1);
    {   HANDLE file = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr); LARGE_INTEGER size{};
        assert(file != INVALID_HANDLE_VALUE && GetFileSizeEx(file,&size) && size.QuadPart == sizeof(DiskValuesV8)); CloseHandle(file); }
    interim.base.version = kVersion8; Raw(path,&interim,sizeof(interim)); Check(path,0,4,1); // Size and version must agree.
    Raw(path,&legacy,sizeof(legacy)); assert(Load(path).textures == 0 && Load(path).anisotropy == 0);
    assert(DeleteFileW(path.c_str()));
    puts("PASS: shared DAT legacy FPS upgrade, field preservation, Native/2X/4X round trips, corruption, bounded replacement retries, failed replacement, and unreadable or newer files kept");
}
}
