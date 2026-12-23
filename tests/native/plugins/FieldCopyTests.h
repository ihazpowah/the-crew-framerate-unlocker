#pragma once

// FieldCopy: the constant-buffer uploader's field copies as a plain memcpy (bit 31, on by default).
// The game's uploader 0x163D370 runs byte for byte in a stand-in image, with its globals, a fake
// immediate context (Map +0x70, Unmap +0x78) and a stand-in for the protector's stub 0xF96082. It
// checks:
// - changed code keeps it from installing;
// - the mapped buffer receives each layout field and the dirty bits are cleared;
// - with the switch on, the stub only sees the sampled comparisons, which catch a stub that changes
//   bytes;
// - with the switch off, every field goes to the stub;
// - overlapping ranges always go to the stub.
namespace FieldCopyTests
{
namespace FC = IntegratedController::FieldCopy;

static const uint8_t UploaderCode[] = {
    0x48, 0x89, 0x6c, 0x24, 0x18, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b,
    0x05, 0xab, 0xb6, 0x65, 0x01, 0x44, 0x8b, 0x0a, 0x4c, 0x8b, 0xf9, 0x4c, 0x8b, 0x40, 0x08, 0x48,
    0x8d, 0x4c, 0x24, 0x30, 0x48, 0x8b, 0xea, 0x4b, 0x8b, 0x3c, 0xc8, 0x48, 0x89, 0x4c, 0x24, 0x28,
    0x41, 0xb9, 0x04, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x47, 0x48, 0xc7, 0x44, 0x24, 0x20, 0x00, 0x00,
    0x00, 0x00, 0x48, 0xf7, 0xd0, 0x48, 0x21, 0x42, 0x10, 0x48, 0x8b, 0x05, 0x90, 0x23, 0xf2, 0x01,
    0x49, 0x8b, 0x57, 0x10, 0x4c, 0x8b, 0x80, 0xe8, 0x01, 0x08, 0x00, 0x4d, 0x8b, 0x70, 0x20, 0x45,
    0x33, 0xc0, 0x49, 0x8b, 0x06, 0x49, 0x8b, 0xce, 0xff, 0x50, 0x70, 0x85, 0xc0, 0x78, 0x66, 0x8b,
    0x47, 0x40, 0x48, 0x89, 0x5c, 0x24, 0x60, 0x48, 0x8b, 0x5f, 0x38, 0x48, 0x8d, 0x0c, 0xc3, 0x48,
    0x89, 0x74, 0x24, 0x68, 0x48, 0x8b, 0x74, 0x24, 0x30, 0x48, 0x3b, 0xd9, 0x74, 0x2d, 0x66, 0x90,
    0x0f, 0xb7, 0x13, 0x0f, 0xb7, 0x4b, 0x04, 0x44, 0x0f, 0xb7, 0x43, 0x06, 0x48, 0x03, 0xd5, 0x48,
    0x03, 0xce, 0xe8, 0x6b, 0x8c, 0x95, 0xff, 0x8b, 0x57, 0x40, 0x48, 0x8b, 0x47, 0x38, 0x48, 0x8d,
    0x14, 0xd0, 0x48, 0x83, 0xc3, 0x08, 0x48, 0x3b, 0xda, 0x75, 0xd5, 0x49, 0x8b, 0x06, 0x49, 0x8b,
    0x57, 0x10, 0x45, 0x33, 0xc0, 0x49, 0x8b, 0xce, 0xff, 0x50, 0x78, 0x48, 0x8b, 0x74, 0x24, 0x68,
    0x48, 0x8b, 0x5c, 0x24, 0x60, 0x48, 0x8b, 0x6c, 0x24, 0x70, 0x48, 0x83, 0xc4, 0x40, 0x41, 0x5f,
    0x41, 0x5e, 0x5f, 0xc3};
static const uint8_t StubCode[] = {0x56, 0xe8, 0x2a, 0xd0, 0x05, 0x04};
static constexpr uintptr_t UploaderRva = 0x163d370, TableRva = 0x2c98a30, RendererRva = 0x355f750;

static void Protect(uint8_t* address, size_t size, DWORD protection)
{
    DWORD previous = 0;
    assert(VirtualProtect(address, size, protection, &previous));
    assert(FlushInstructionCache(GetCurrentProcess(), address, size));
}

static void JumpTo(uint8_t* at, const void* target)
{
    std::vector<uint8_t> bytes;
    Add(bytes, 0x48, 0xb8);
    AddInt64(bytes, reinterpret_cast<uintptr_t>(target));
    Add(bytes, 0xff, 0xe0); // jmp rax
    Protect(at, bytes.size(), PAGE_EXECUTE_READWRITE);
    memcpy(at, bytes.data(), bytes.size());
    Protect(at, bytes.size(), PAGE_EXECUTE_READ);
}

// The immediate context as the uploader calls it, the stand-in stub, and what they saw.
static uint8_t gpu[256];
static void* resource = reinterpret_cast<void*>(0x5eed);
static int maps = 0, unmaps = 0, stubCalls = 0;
static bool corrupt = false;
static HRESULT STDMETHODCALLTYPE FakeMap(void*, void* mapped, UINT subresource, UINT type, UINT flags, D3D11_MAPPED_SUBRESOURCE* out)
{
    assert(mapped == resource && subresource == 0 && type == D3D11_MAP_WRITE_DISCARD && flags == 0);
    ++maps;
    out->pData = gpu;
    out->RowPitch = out->DepthPitch = 0;
    return S_OK;
}
static void STDMETHODCALLTYPE FakeUnmap(void*, void* mapped, UINT subresource)
{
    assert(mapped == resource && subresource == 0);
    ++unmaps;
}
static void* __fastcall StandIn(void* destination, const void* source, size_t size)
{
    ++stubCalls;
    memmove(destination, source, size);
    if (corrupt && size) static_cast<uint8_t*>(destination)[0] ^= 1;
    return destination;
}

struct Field { uint16_t source, unused, destination, size; };
static const Field fields[] = {{0x20, 0, 0x00, 16}, {0x30, 0, 0x40, 64}, {0x70, 0, 0x10, 12}};

static void Check()
{
    assert(FC::Overlaps(0x1000, 0x1008, 16) && FC::Overlaps(0x1008, 0x1000, 16) && !FC::Overlaps(0x1000, 0x1010, 16) &&
           !FC::Overlaps(0x1010, 0x1000, 16));

    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    const uintptr_t savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    GameBuild::Select(0x535a000, 0x58bef6d2);
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, GameBuild::ImageSize(), MEM_RESERVE, PAGE_NOACCESS));
    assert(image);
    g_gameModuleBase = uintptr_t(image);
    for (uintptr_t rva : {UploaderRva, FC::StubRva, TableRva, RendererRva})
        assert(VirtualAlloc(image + (rva & ~uintptr_t(4095)), 4096, MEM_COMMIT, PAGE_READWRITE));
    memcpy(image + UploaderRva, UploaderCode, sizeof(UploaderCode));
    memcpy(image + FC::StubRva, StubCode, sizeof(StubCode));
    assert(RecordInit::Fnv1a(UploaderCode + 5, sizeof(UploaderCode) - 5) == FC::UploaderCodeHash &&
           RecordInit::Fnv1a(StubCode, sizeof(StubCode)) == FC::StubHash);
    Protect(image + (UploaderRva & ~uintptr_t(4095)), 4096, PAGE_EXECUTE_READ);
    Protect(image + (FC::StubRva & ~uintptr_t(4095)), 4096, PAGE_EXECUTE_READ);

    // Any changed byte in the uploader after its first five bytes, or in the stub, keeps it out.
    const auto flip = [&](uintptr_t rva)
    {
        Protect(image + rva, 1, PAGE_EXECUTE_READWRITE);
        image[rva] ^= 0x40;
        Protect(image + rva, 1, PAGE_EXECUTE_READ);
    };
    FC::installed = 0;
    for (uintptr_t rva : {FC::UploaderCodeRva, FC::CallRva + 2, UploaderRva + sizeof(UploaderCode) - 1, FC::StubRva + 3})
    {
        flip(rva);
        FC::Install();
        flip(rva);
        assert(!FC::installed && !strcmp(FC::installStep, "code differs"));
    }
    flip(UploaderRva); // another plugin's entry hook does not matter
    FC::Install();
    flip(UploaderRva);
    const uint64_t bit = uint64_t(1) << CpuAb::FieldCopyBit;
    if (!(FC::installed & bit)) fprintf(stderr, "field copy install: %s\n", FC::installStep);
    assert((FC::installed & bit) && FC::copyNative == reinterpret_cast<FC::CopyFunction>(image + FC::StubRva));
    JumpTo(image + FC::StubRva, reinterpret_cast<const void*>(&StandIn));

    // The objects the uploader reads.
    alignas(16) static uint8_t layout[0x50]{};
    *reinterpret_cast<const Field**>(layout + 0x38) = fields;
    *reinterpret_cast<uint32_t*>(layout + 0x40) = uint32_t(std::size(fields));
    *reinterpret_cast<uint64_t*>(layout + 0x48) = 0x0f0;
    static uintptr_t layouts[4] = {0, 0, uintptr_t(layout), 0};
    static uintptr_t table[2] = {0, uintptr_t(layouts)};
    *reinterpret_cast<uintptr_t*>(image + TableRva) = uintptr_t(table);
    static void* vtable[16] = {};
    vtable[0x70 / 8] = reinterpret_cast<void*>(&FakeMap);
    vtable[0x78 / 8] = reinterpret_cast<void*>(&FakeUnmap);
    static void* context[1] = {vtable};
    static uintptr_t holder[5] = {0, 0, 0, 0, uintptr_t(context)}; // +0x20: the immediate context
    static std::vector<uint8_t> renderer(0x80270);
    *reinterpret_cast<uintptr_t*>(renderer.data() + 0x801e8) = uintptr_t(holder);
    *reinterpret_cast<uintptr_t*>(image + RendererRva) = uintptr_t(renderer.data());
    alignas(16) static uint8_t wrapper[0x20]{};
    *reinterpret_cast<void**>(wrapper + 0x10) = resource;
    alignas(16) static uint8_t descriptor[0xc0];
    for (size_t i = 0; i < sizeof(descriptor); ++i) descriptor[i] = uint8_t(i * 7 + 3);
    *reinterpret_cast<uint32_t*>(descriptor) = 2; // the layout's index

    using Uploader = void(__fastcall*)(void*, uint32_t*);
    const auto upload = reinterpret_cast<Uploader>(image + UploaderRva);
    const auto run = [&](int times)
    {
        for (int i = 0; i < times; ++i)
        {
            *reinterpret_cast<uint64_t*>(descriptor + 16) = 0xfff;
            memset(gpu, 0xcd, sizeof(gpu));
            upload(wrapper, reinterpret_cast<uint32_t*>(descriptor));
            for (const Field& f : fields) assert(!memcmp(gpu + f.destination, descriptor + f.source, f.size));
            assert(*reinterpret_cast<uint64_t*>(descriptor + 16) == 0xf0f); // the layout's dirty bits cleared
        }
    };
#ifdef THECREW_CPU_AB
    assert(CpuAb::ReleaseBits & bit); // on by default, as in a release build
    const uint64_t always = CpuAb::abAlways.load();
    CpuAb::abAlways.store(always | bit);
#endif
    const auto counted = [](FC::Counter c) { return FC::counters[c].load(); };
    run(22); // 66 copies, past the first read of the switch
    const uint64_t fast = counted(FC::Fast), checked = counted(FC::Checked);
    stubCalls = maps = unmaps = 0;
    run(100);
    assert(maps == 100 && unmaps == 100);
#ifdef THECREW_CPU_AB
    // With the switch on, the stub only makes the sampled comparisons, into scratch.
    assert(counted(FC::Fast) - fast == 300 && stubCalls == int(counted(FC::Checked) - checked) && stubCalls >= 1);
    assert(counted(FC::Mismatch) == 0);
    corrupt = true;
    run(90);
    corrupt = false;
    assert(counted(FC::Mismatch) >= 1);
    // With the switch off, every field goes to the stub.
    CpuAb::abAlways.store(always & ~bit);
    run(22);
    stubCalls = 0;
    const uint64_t native = counted(FC::Native);
    run(10);
    assert(stubCalls == 30 && counted(FC::Native) - native == 30);
    CpuAb::abAlways.store(always | bit);
    run(22);
#else
    assert(stubCalls == 0);
#endif

    // Overlapping ranges go to the stub.
    alignas(16) uint8_t overlap[64];
    for (int i = 0; i < 64; ++i) overlap[i] = uint8_t(i);
    stubCalls = 0;
    assert(FC::Copy(overlap + 4, overlap, 32) == overlap + 4 && stubCalls == 1);
    for (int i = 0; i < 32; ++i) assert(overlap[4 + i] == uint8_t(i));
#ifdef THECREW_CPU_AB
    CpuAb::abAlways.store(always);
#endif

    void* site = image + FC::CallRva;
    assert(MH_DisableHook(site) == MH_OK && MH_RemoveHook(site) == MH_OK);
    FC::installed = 0;
    FC::copyNative = nullptr;
    FC::installStep = "not attempted";
    VirtualFree(image, 0, MEM_RELEASE);
    g_gameModuleBase = savedBase;
    GameBuild::alternate.store(alternate);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
    puts("PASS: field copy (the game's constant-buffer uploader copies each field with a plain memcpy, its stub sees "
         "only sampled comparisons that catch a changed byte, everything with the switch off and any overlap; "
         "changed code does not install)");
}
}
