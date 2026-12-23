#pragma once

// The render thread's constant-buffer field copies without the protector's memcpy stub.
//
// Between the two phases of each render command, 0x168CB40 calls the renderer's flush (object
// 0x355F750, vtable +0x48 = 0x1611280). For each dirty constant buffer, the flush calls the uploader
// 0x163D370 (through the jump at 0x163D360). The uploader maps the buffer on the immediate context
// with WRITE_DISCARD and copies each field of the buffer's layout with
// `call 0xF96082(destination, source, size)` at 0x163D412, then unmaps it. 0xF96082 is the
// protector's memcpy import stub, `push rsi; call 0x4FF30B2`: mutated code with junk arithmetic,
// scattered jumps and locked `xchg [rsp]` moves. The game calls it from 1,339 sites, and this one
// carries almost all of its cost on the render thread.
//
// Measured 2026-11-14 at a night city spot (capture city-night-release-1114):
// - 0.163 ms per frame of protected code under the flush;
// - no busy-pool worker running a job during 55% of the flush, so most of a saving reaches frame time.
//
// Here that CALL goes to Copy: a plain memcpy when the ranges do not overlap. An overlapping copy,
// which an upload never has, goes to the stub. The caller ignores the result and keeps nothing in
// volatile registers across the CALL.
//
// In-game A/B, 2026-11-14, 300 s each, measured:
// - parked at the night city spot (from 30 s, 12 pairs): mean frame -0.061 +/- 0.004 ms (on faster in
//   all 12 pairs), p99 -0.096 ms (10 of 12), 236.3 to 239.8 FPS;
// - driving in the city (13 pairs): mean -0.032 +/- 0.005 ms (12 of 13), 345.8 to 349.4 FPS;
// - about 2,000-2,500 copies per frame;
// - in a test build every 256th copy is also made with the stub into scratch and compared with the
//   source: 2,260,166 comparisons, 0 mismatches, so the stub is a plain copy.
//
// It installs only when the uploader after its first five bytes (which another plugin may hook), the
// stub's first six bytes and the CALL's target match the Ubisoft build. A test build can switch it
// with A/B bit 31 (on by default). Released on 2026-11-14.
namespace IntegratedController::FieldCopy
{
using namespace CpuAb;

static std::atomic<uint64_t> installed{0};

enum Counter { Fast, Overlap, Native, Checked, Mismatch, CounterCount };
static std::atomic<uint64_t> counters[CounterCount]{};

#ifdef THECREW_CPU_AB
// Only the render thread reaches this CALL, so a plain load and store is enough for the status line.
static void Count(Counter counter)
{
    counters[counter].store(counters[counter].load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}
// The switch is read every 64 calls, so the A/B clock read costs nothing per call.
static bool Active()
{
    static thread_local uint32_t calls = 0;
    static thread_local bool active = false;
    if ((calls++ & 63) == 0) active = Enabled(FieldCopyBit);
    return active;
}
#else
static void Count(Counter) {}
static constexpr bool Active() { return true; }
#endif

using CopyFunction = void*(__fastcall*)(void* destination, const void* source, size_t size);
static CopyFunction copyNative = nullptr;

static bool Overlaps(uintptr_t destination, uintptr_t source, size_t size)
{
    return destination < source + size && source < destination + size;
}

// A non-overlapping copy with fields up to 64 bytes inline: every load before every store, two
// possibly overlapping moves per size class (SSE2, the ASI's baseline), the CRT memcpy above that.
// Layout fields are mostly a few vectors, and the per-call dispatch of memcpy was most of the
// plugin's copy (offline fieldcopy kernel, 2026-11-15).
static void CopyNonOverlapping(void* destination, const void* source, size_t size)
{
    auto* d = static_cast<uint8_t*>(destination); const auto* s = static_cast<const uint8_t*>(source);
    if (size >= 16)
    {
        if (size > 64) { memcpy(d, s, size); return; }
        const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s));
        const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + size - 16));
        if (size > 32)
        {
            const __m128i c = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + 16));
            const __m128i e = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + size - 32));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(d), a); _mm_storeu_si128(reinterpret_cast<__m128i*>(d + 16), c);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(d + size - 32), e); _mm_storeu_si128(reinterpret_cast<__m128i*>(d + size - 16), b);
            return;
        }
        _mm_storeu_si128(reinterpret_cast<__m128i*>(d), a); _mm_storeu_si128(reinterpret_cast<__m128i*>(d + size - 16), b);
        return;
    }
    if (size >= 8) { uint64_t a, b; memcpy(&a, s, 8); memcpy(&b, s + size - 8, 8); memcpy(d, &a, 8); memcpy(d + size - 8, &b, 8); return; }
    if (size >= 4) { uint32_t a, b; memcpy(&a, s, 4); memcpy(&b, s + size - 4, 4); memcpy(d, &a, 4); memcpy(d + size - 4, &b, 4); return; }
    for (size_t i = 0; i < size; ++i) d[i] = s[i];
}

static void* __fastcall Copy(void* destination, const void* source, size_t size)
{
    if (!Active())
    {
        Count(Native);
        return copyNative(destination, source, size);
    }
    if (Overlaps(reinterpret_cast<uintptr_t>(destination), reinterpret_cast<uintptr_t>(source), size))
    {
        Count(Overlap);
        return copyNative(destination, source, size);
    }
#ifdef THECREW_CPU_AB
    static thread_local uint32_t fast = 0;
    static thread_local uint8_t scratch[4096];
    if ((++fast & 255) == 0 && size <= sizeof(scratch))
    {
        copyNative(scratch, source, size);
        Count(Checked);
        if (memcmp(scratch, source, size)) Count(Mismatch);
    }
#endif
    CopyNonOverlapping(destination, source, size);
    Count(Fast);
    return destination;
}

// The uploader 0x163D370 after its first five bytes, through its RET at 0x163D453.
static constexpr uintptr_t UploaderCodeRva = 0x163d375;
static constexpr uint32_t UploaderCodeSize = 0xdf;
static constexpr uint64_t UploaderCodeHash = 0x80d7d33863dc717eull;
static constexpr uintptr_t CallRva = 0x163d412;
static constexpr uintptr_t StubRva = 0xf96082;
static constexpr uint32_t StubSize = 6;
static constexpr uint64_t StubHash = 0x9e7895a292cd0be8ull;

static const char* installStep = "not attempted";

static void Install()
{
    installStep = "code differs";
    const uintptr_t code = GameBuild::At(g_gameModuleBase, UploaderCodeRva);
    const uintptr_t stubCode = GameBuild::At(g_gameModuleBase, StubRva);
    if (!RecordInit::CodeMatches(code, UploaderCodeSize, UploaderCodeHash) ||
        !RecordInit::CodeMatches(stubCode, StubSize, StubHash)) return;
    installStep = "call target differs";
    const uintptr_t site = code + (CallRva - UploaderCodeRva);
    int32_t displacement = 0;
    if (!SafeCopyFrom(site + 1, &displacement, sizeof(displacement)) || site + 5 + intptr_t(displacement) != stubCode) return;
    installStep = "no stub memory";
    const uintptr_t memory = AllocateNear(g_gameModuleBase);
    if (!memory) return;
    copyNative = reinterpret_cast<CopyFunction>(stubCode);
    const auto bytes = RecordInit::BuildStub(memory, reinterpret_cast<uintptr_t>(&Copy), site + 5);
    const int64_t distance = int64_t(site + 5) - int64_t(memory);
    void* target = reinterpret_cast<void*>(site);
    DWORD previous = 0;
    installStep = "stub not ready";
    if (distance > -0x7fff0000ll && distance < 0x7fff0000ll && bytes.size() <= AllocationSize)
    {
        memcpy(reinterpret_cast<void*>(memory), bytes.data(), bytes.size());
        if (VirtualProtect(reinterpret_cast<void*>(memory), AllocationSize, PAGE_EXECUTE_READ, &previous) &&
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(memory), AllocationSize))
        {
            installStep = "hook failed";
            if (MH_CreateHook(target, reinterpret_cast<void*>(memory), nullptr) == MH_OK)
            {
                if (MH_EnableHook(target) == MH_OK)
                {
                    installStep = "installed";
                    installed.fetch_or(uint64_t(1) << FieldCopyBit);
                    return;
                }
                MH_RemoveHook(target);
            }
        }
    }
    VirtualFree(reinterpret_cast<void*>(memory), 0, MEM_RELEASE);
}

#ifdef THECREW_CPU_AB
// Since installed: plain copies, overlapping ones sent to the stub, copies with the switch off, sampled
// comparisons against the stub and their mismatches (must stay 0).
static void Report(FILE* file)
{
    const auto n = [](Counter counter) { return static_cast<unsigned long long>(counters[counter].load(std::memory_order_relaxed)); };
    fprintf(file, "field copy %s fast %llu overlap %llu native %llu checked %llu mismatches %llu\n", installStep, n(Fast),
        n(Overlap), n(Native), n(Checked), n(Mismatch));
}
#endif
}
