#pragma once

// A world train takes its route position from a whole-millisecond clock read at an uneven
// moment in each frame, so its steps differ by tens of percent at high frame rates.
// Return a steady position instead, advanced by the update's elapsed seconds.
namespace IntegratedController::TrainMotion
{
static constexpr uintptr_t Position = 0xb75940;
static constexpr size_t MotionCapacity = 256;
struct Motion { double position = 0, speed = 0; uint32_t samples = 0; };
using PositionFn = float(__fastcall*)(uintptr_t);
static PositionFn original = nullptr;
static uintptr_t stubAllocation = 0;
static bool installed = false;
static std::mutex motionLock;
// Keys are never dereferenced: a stale or reused one only restarts through the jump check.
static std::unordered_map<uintptr_t,Motion> motions;

static double Advance(Motion& motion, double native, double seconds)
{
    const double predicted = motion.position + motion.speed * seconds, error = native - predicted;
    // A first sample or a jump, such as a looped route's wrap, restarts from the native position.
    if (!motion.samples || !(std::fabs(error) <= 1)) { motion = {native,0,1}; return native; }
    // Position gain of a growing line fit, down to an 80 ms exponential. Errors decay over about 160 ms.
    const double n = ++motion.samples, gain = std::max(2*(2*n-1)/(n*(n+1)),1-std::exp(-seconds/.08));
    motion.position = predicted + gain * error;
    motion.speed += gain * gain / (2 - gain) * error / seconds;
    return motion.position;
}

static float __fastcall Steady(uintptr_t train, float seconds)
{
    const float native = original(train);
    float limit = 0;
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() || !(seconds > 0) ||
        !SafeRead(train + 0x3c8,&limit)) return native;
    double steady = native;
    try
    {
        std::lock_guard<std::mutex> guard(motionLock);
        if (motions.size() >= MotionCapacity) motions.clear();
        steady = Advance(motions[train],native,seconds);
    }
    catch (...) {}
    // The bounds the native position function applies.
    return steady < 0 ? 0 : steady > limit ? limit : float(steady);
}

static std::vector<uint8_t> BuildStub(uintptr_t helper)
{
    // Both native callers hold their elapsed seconds in XMM8; pass it as the second argument.
    std::vector<uint8_t> bytes;
    Add(bytes,0x41,0x0f,0x28,0xc8,0x48,0xb8); AddInt64(bytes,helper); Add(bytes,0xff,0xe0);
    return bytes;
}

// Original-byte records, authenticated against both inputs in game-builds.json.
static constexpr uint8_t EntryCode[]{0x40,0x53,0x48,0x83,0xec,0x60};
static constexpr uint8_t BatchCallCode[]{0xe8,0xe8,0x0d,0x00,0x00};
static constexpr uint8_t UpdateCallCode[]{0xe8,0x39,0xa6,0xfe,0xff};
// Each caller divides the position change by its elapsed seconds in XMM8.
static constexpr uint8_t StepCode[]{0xf3,0x41,0x0f,0x5e,0xc0};
struct Site { uintptr_t rva; const uint8_t* bytes; size_t size; };
static constexpr Site Sites[]{
    {Position,EntryCode,sizeof(EntryCode)},
    {0xb74b53,BatchCallCode,sizeof(BatchCallCode)}, {0xb74b95,StepCode,sizeof(StepCode)},
    {0xb8b302,UpdateCallCode,sizeof(UpdateCallCode)}, {0xb8b344,StepCode,sizeof(StepCode)}
};
static bool Validate()
{
    if (!g_gameModuleBase) return false;
    uint8_t actual[32]{};
    for (const auto& site : Sites)
    {
        const uintptr_t address = GameBuild::At(g_gameModuleBase,site.rva);
        if (!address || !SafeCopyFrom(address,actual,site.size) ||
            !GameBuild::Matches(site.rva,actual,site.bytes,site.size)) return false;
    }
    return true;
}
static bool Install()
{
    if (installed) return true;
    if (!Validate()) return false;
    const uintptr_t allocation = AllocateNear(g_gameModuleBase);
    if (!allocation) return false;
    const auto code = BuildStub(uintptr_t(Steady));
    memcpy(reinterpret_cast<void*>(allocation),code.data(),code.size());
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(allocation),AllocationSize,PAGE_EXECUTE_READ,&old) ||
        !FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(allocation),AllocationSize))
    { VirtualFree(reinterpret_cast<void*>(allocation),0,MEM_RELEASE); return false; }
    void* target = reinterpret_cast<void*>(GameBuild::At(g_gameModuleBase,Position));
    const bool created = MH_CreateHook(target,reinterpret_cast<void*>(allocation),reinterpret_cast<void**>(&original)) == MH_OK;
    if (created && MH_EnableHook(target) == MH_OK)
    { stubAllocation = allocation; installed = true; return true; }
    if (!created || MapCursor::RetireHook(target)) VirtualFree(reinterpret_cast<void*>(allocation),0,MEM_RELEASE);
    return false;
}
}
