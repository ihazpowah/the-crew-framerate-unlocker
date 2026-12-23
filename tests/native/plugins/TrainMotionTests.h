#pragma once

namespace TrainMotionTests
{
using namespace IntegratedController;
using namespace IntegratedController::TrainMotion;

static float scripted = 0;
static float __fastcall ScriptedPosition(uintptr_t) { return scripted; }
static uint8_t controller[0x400];

static void CheckMotion()
{
    const uintptr_t train = uintptr_t(controller);
    float& limit = *reinterpret_cast<float*>(controller+0x3c8); limit = 1e5f;
    // Uneven 2.5 to 4.5 ms frames, as captured live.
    double seconds = 0; unsigned frame = 0;
    const auto next = [&] { const double step = .0025+.002*((frame++*7919)%101)/100; seconds += step; return float(step); };
    const auto millis = [&] { return std::floor(seconds*1000)/1000; };
    // A whole-millisecond clock at 31 m/s: the native speed swings widely, the steady one does not.
    constexpr double route = 20000, speed = 31;
    double previousNative = route, previousSteady = route, nativeWorst = 0, steadyWorst = 0, offsetWorst = 0;
    for (int i = 0; i < 3000; ++i)
    {
        const float step = next(); scripted = float(route+speed*millis());
        const double steady = Steady(train,step);
        if (i > 600)
        {
            nativeWorst = std::max(nativeWorst,std::fabs((scripted-previousNative)/step-speed));
            steadyWorst = std::max(steadyWorst,std::fabs((steady-previousSteady)/step-speed));
            offsetWorst = std::max(offsetWorst,std::fabs(steady-(route+speed*seconds)));
        }
        previousNative = scripted; previousSteady = steady;
    }
    assert(nativeWorst > 8 && steadyWorst < 2.5 && offsetWorst < .05);
    assert(motions.size() == 1 && motions.at(train).samples > 600);
    const auto settle = [&](double start, double rate, int frames)
    {
        const double from = seconds; float last = 0;
        for (int i = 0; i < frames; ++i)
        {
            const float step = next(); scripted = std::clamp(float(start+rate*(millis()-from)),0.f,limit);
            last = Steady(train,step); assert(last >= 0 && last <= limit);
        }
        return last;
    };
    // A jump such as a looped route's wrap returns the native position and measures speed again.
    scripted = 7; assert(Steady(train,.003f) == 7.f && motions.at(train).samples == 1);
    const float resumed = settle(7,speed,600);
    assert(std::fabs(resumed-scripted) < .1 && std::fabs(motions.at(train).speed-speed) < 1);
    // An abrupt reversal restarts instead of dragging the old speed along.
    settle(scripted,-speed,600); assert(std::fabs(motions.at(train).speed+speed) < 1);
    // A stopped train settles on the native position.
    const float stopped = scripted;
    assert(std::fabs(settle(stopped,0,1200)-stopped) < .01 && std::fabs(motions.at(train).speed) < .05);
    // Native bounds hold while the steady position would overshoot them.
    limit = stopped+20; assert(std::fabs(settle(stopped,speed,1200)-limit) < .01);
    assert(settle(limit,-speed,1200) < .01f); limit = 1e5f;
    // Unusable steps and disabled presentation return the native position untouched.
    const auto kept = motions.at(train).samples; scripted = 55;
    for (const float step : {0.f,-1.f,std::numeric_limits<float>::quiet_NaN()}) assert(Steady(train,step) == 55.f);
    g_presentationActive.store(false); assert(Steady(train,.003f) == 55.f); g_presentationActive.store(true);
    g_highFpsPresentationEnabled.store(false); assert(Steady(train,.003f) == 55.f); g_highFpsPresentationEnabled.store(true);
    assert(motions.at(train).samples == kept);
    // A nonfinite native position restarts without poisoning later samples.
    scripted = std::numeric_limits<float>::quiet_NaN(); Steady(train,.003f);
    scripted = 55; assert(Steady(train,.003f) == 55.f); assert(Steady(train,.003f) == 55.f);
    // An infinite step restarts too.
    assert(Steady(train,std::numeric_limits<float>::infinity()) == 55.f && motions.at(train).samples == 1);
    // Stale keys cannot accumulate.
    for (uintptr_t key = 0x1000; motions.size() < MotionCapacity; ++key) motions[key];
    Steady(train,.003f); assert(motions.size() == 1 && motions.at(train).samples == 1);
    motions.clear();
}
static void CheckStub()
{
    // A native-style caller: elapsed seconds in nonvolatile XMM8 and nothing in XMM1.
    const uintptr_t train = uintptr_t(controller);
    const auto stub = BuildStub(uintptr_t(Steady));
    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr,CodePageSize,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    assert(code); memcpy(code,stub.data(),stub.size());
    std::vector<uint8_t> caller;
    Add(caller,0x48,0x83,0xec,0x38,0x44,0x0f,0x29,0x44,0x24,0x20,0x44,0x0f,0x28,0xc1,0x0f,0x57,0xc9,0x48,0xb8); AddInt64(caller,uintptr_t(code));
    Add(caller,0xff,0xd0,0x44,0x0f,0x28,0x44,0x24,0x20,0x48,0x83,0xc4,0x38,0xc3);
    memcpy(code+0x100,caller.data(),caller.size());
    assert(FinalizeCallbackCode(uintptr_t(code)));
    const auto call = reinterpret_cast<float(__fastcall*)(uintptr_t,float)>(code+0x100);
    scripted = 100; call(train,.003f);
    scripted = 100.1f; call(train,.003f);
    assert(std::fabs(motions.at(train).speed-.1/.003) < .01);
    motions.clear();
    VirtualFree(code,0,MEM_RELEASE);
}
static void CheckInstallation()
{
    const auto savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    const auto initialized = MH_Initialize(); assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    for (bool steam : {false,true})
    {
        assert(GameBuild::Select(steam?0x5252000:0x535a000,steam?0x58bf0020:0x58bef6d2));
        auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr,GameBuild::ImageSize(),MEM_RESERVE,PAGE_NOACCESS));
        assert(image); g_gameModuleBase = uintptr_t(image);
        const auto address = [&](uintptr_t rva) { return GameBuild::At(g_gameModuleBase,rva); };
        for (const auto& site : Sites)
        {
            const uintptr_t start = address(site.rva)&~uintptr_t(4095);
            const uintptr_t end = (address(site.rva)+site.size+4095)&~uintptr_t(4095);
            assert(VirtualAlloc(reinterpret_cast<void*>(start),end-start,MEM_COMMIT,PAGE_READWRITE));
            memcpy(reinterpret_cast<void*>(address(site.rva)),GameBuild::Signature(site.rva,site.bytes,site.size),site.size);
        }
        assert(Validate());
        for (const auto& site : Sites)
        {
            auto* byte = reinterpret_cast<uint8_t*>(address(site.rva)); *byte ^= 0x80;
            assert(!Validate() && !Install()); *byte ^= 0x80;
        }
        DWORD old = 0;
        assert(VirtualProtect(reinterpret_cast<void*>(address(Position)&~uintptr_t(4095)),4096,PAGE_EXECUTE_READ,&old));
        assert(MH_CreateHook(reinterpret_cast<void*>(address(Position)),reinterpret_cast<void*>(Steady),nullptr) == MH_OK);
        assert(!Install() && !installed); // Existing hooks are never removed on a creation conflict.
        assert(MH_RemoveHook(reinterpret_cast<void*>(address(Position))) == MH_OK);
        assert(Install() && Install() && installed && stubAllocation);
        assert(*reinterpret_cast<uint8_t*>(address(Position)) == 0xe9);
        assert(MH_DisableHook(reinterpret_cast<void*>(address(Position))) == MH_OK);
        assert(MH_RemoveHook(reinterpret_cast<void*>(address(Position))) == MH_OK);
        assert(Validate());
        VirtualFree(reinterpret_cast<void*>(stubAllocation),0,MEM_RELEASE);
        stubAllocation = 0; installed = false; VirtualFree(image,0,MEM_RELEASE);
    }
    g_gameModuleBase = savedBase;
    GameBuild::Select(alternate?0x5252000:0x535a000,alternate?0x58bf0020:0x58bef6d2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
}
static void Check()
{
    const bool hooks = g_cpuInterpolationHooksInstalled.exchange(true), active = g_presentationActive.exchange(true), pipeline = g_highFpsPresentationEnabled.exchange(true);
    original = ScriptedPosition; motions.clear();
    CheckMotion(); CheckStub();
    g_cpuInterpolationHooksInstalled.store(hooks); g_presentationActive.store(active); g_highFpsPresentationEnabled.store(pipeline);
    CheckInstallation();
    puts("PASS: train motion steady speed from a millisecond clock, restart, bounds, native passthrough, XMM8 stub and both-build hook validation");
}
}
