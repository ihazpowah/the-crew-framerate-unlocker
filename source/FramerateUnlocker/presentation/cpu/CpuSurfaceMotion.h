#pragma once

// Native dispatch opens the shared producer-input phase before queuing the
// movement operators. Keep the ABI hooks here, outside the frame lifecycle.
using CpuParticleProducerFn=void(__fastcall*)(uintptr_t,float);
static CpuParticleProducerFn g_cpuParticleProducerOriginal=nullptr;
static void __fastcall CpuParticleProducerHook(uintptr_t manager,float dt)
{
    try { RefreshCpuFrameInputsForProduction(); } catch (...) {}
    g_cpuParticleProducerOriginal(manager,dt);
}

static constexpr size_t CpuSurfaceStateSize=0x180;
static constexpr size_t CpuSurfaceDisplacementOffset=0x100;
static constexpr size_t CpuSurfaceDisplacementSize=0x10;
using CpuSurfaceMotionFn=void(__fastcall*)(uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static CpuSurfaceMotionFn g_cpuSurfaceMotionOriginal=nullptr;
static bool PrepareCpuSurfaceMotion(uintptr_t state,uintptr_t op,uintptr_t parameters,uint8_t* copy)
{
    // Avoid taking the presentation lock for disabled native simulation.
    if (!CpuInterpolationEnabled() || !g_presentationActive.load()) return false;
    PresentationLock lock(&g_presentationLock);
    const auto frame=CpuFrameForPhase(CpuFramePhase::ProducerInputs);
    if (!frame) return false;
    const auto indexed=frame->surfaceEmittersByState.find(state);
    if (indexed==frame->surfaceEmittersByState.end() || !indexed->second) return false;
    const auto found=frame->particleEmitters.find(indexed->second);
    if (found==frame->particleEmitters.end()) return false;
    const auto& sample=found->second;
    if (sample.nitro || sample.ambiguous || sample.state!=state ||
        !((sample.type>=1 && sample.type<=5) || sample.type==7) ||
        !ValidateCpuTyreEmitter(*frame,sample,true)) return false;
    uintptr_t table=0,liveState=0,config=0,operators=0,liveParameters=0,function=0;
    unsigned count=0; uint8_t local=~0u;
    const uintptr_t emitter=indexed->second;
    if (!ReadNonNullPointer(emitter,&table) || table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) ||
        !SafeRead(emitter+0x60,&liveState) || liveState!=state ||
        !ReadNonNullPointer(emitter+0x130,&config) || !SafeRead(config+1,&local) || local ||
        !ReadNonNullPointer(emitter+0x68,&operators) || !SafeRead(emitter+0x70,&count) || !count || count>64 ||
        op<operators || (op-operators)%0x90 || (op-operators)/0x90>=count ||
        !SafeRead(op,&function) || function!=GameBuild::At(g_gameModuleBase,0x166b810) ||
        !SafeRead(emitter+0x78,&liveParameters) || liveParameters!=parameters ||
        !SafeCopyFrom(state,copy,CpuSurfaceStateSize) || copy[0x178]) return false;
    // 166B810 reads the state descriptor and updates its pointed-to particle
    // and optional mesh arrays synchronously. It does not write the descriptor
    // or retain its address. All native simulation inputs stay identical except
    // emitter displacement, whose curve/complement would drag existing smoke.
    // The birth operator still receives the real state and its spawn sweep.
    memset(copy+CpuSurfaceDisplacementOffset,0,CpuSurfaceDisplacementSize);
    return true;
}
static void __fastcall CpuSurfaceMotionHook(uintptr_t context,uintptr_t state,uintptr_t op,uintptr_t parameters)
{
    alignas(16) uint8_t copy[CpuSurfaceStateSize]; bool prepared=false;
    try { prepared=PrepareCpuSurfaceMotion(state,op,parameters,copy); } catch (...) {}
    g_cpuSurfaceMotionOriginal(context,prepared ? uintptr_t(copy) : state,op,parameters);
}
static bool InstallCpuSurfaceMotionHook()
{
    static const uint8_t signature[]={0x4c,0x8b,0xdc,0x49,0x89,0x4b,0x08,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41};
    static const uint8_t producerSignature[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
    const uintptr_t target=GameBuild::At(g_gameModuleBase,0x166b810),producer=GameBuild::At(g_gameModuleBase,0x16585a0);
    uint8_t actual[sizeof(signature)];
    if (!target || !producer || !SafeCopyFrom(target,actual,sizeof(actual)) ||
        !GameBuild::Matches(0x166b810,actual,signature,sizeof(signature))) return false;
    if (!SafeCopyFrom(producer,actual,sizeof(producerSignature)) ||
        !GameBuild::Matches(0x16585a0,actual,producerSignature,sizeof(producerSignature))) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(target),reinterpret_cast<void*>(&CpuSurfaceMotionHook),
        reinterpret_cast<void**>(&g_cpuSurfaceMotionOriginal))!=MH_OK) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(producer),reinterpret_cast<void*>(&CpuParticleProducerHook),
        reinterpret_cast<void**>(&g_cpuParticleProducerOriginal))!=MH_OK)
    { MH_RemoveHook(reinterpret_cast<void*>(target)); return false; }
    if (MH_QueueEnableHook(reinterpret_cast<void*>(target))==MH_OK &&
        MH_QueueEnableHook(reinterpret_cast<void*>(producer))==MH_OK && MH_ApplyQueued()==MH_OK) return true;
    MH_DisableHook(reinterpret_cast<void*>(producer)); MH_DisableHook(reinterpret_cast<void*>(target));
    MH_RemoveHook(reinterpret_cast<void*>(producer)); MH_RemoveHook(reinterpret_cast<void*>(target)); return false;
}
