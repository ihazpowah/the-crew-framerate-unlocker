#pragma once

// Private particle-emission inputs preserve native simulation and delay handling.
static constexpr uintptr_t CpuParticleEmitterVtableRva=0x21dffc0;
using CpuParticleEmitterFn=void(__fastcall*)(uintptr_t,float);
static CpuParticleEmitterFn g_cpuParticleEmitterOriginal=nullptr;
static std::atomic<bool> g_cpuParticleEmitterInstalled{false};
static bool InstallCpuSurfaceMotionHook();
static bool ValidateCpuNosEmitter(const CpuPresentationSnapshot&,const CpuParticleEmitterSample&);
static bool ValidateCpuTyreEmitter(const CpuPresentationSnapshot&,const CpuParticleEmitterSample&,bool);
static bool SelectCpuNosEmitterDelta(const CpuPresentationSnapshot&,const CpuParticleEmitterSample&,const uint8_t*,float*);
static bool SelectCpuTyreEmitterDelta(const CpuPresentationSnapshot&,const CpuParticleEmitterSample&,const uint8_t*,float*);
static void RecordCpuTyreEmitterDelivery(const CpuParticleEmitterSample&,uint8_t*);
static bool ValidateCpuParticleEmitter(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,bool rendering=false)
{ return sample.nitro ? ValidateCpuNosEmitter(frame,sample) : ValidateCpuTyreEmitter(frame,sample,rendering); }
static bool ReadCpuParticleActorWorld(uintptr_t actor,uint64_t identity,float* world)
{
    alignas(16) uint8_t actorPose[0x50]; uint64_t id=~0ull;
    if (!SafeRead(actor+8,&id) || id!=identity ||
        !SafeCopyFrom(actor+0x240,actorPose,sizeof(actorPose)) ||
        !SafeRead(actor+8,&id) || id!=identity) return false;
    NativeTransformResource pose{};
    memcpy(pose.matrix,actorPose+0x20,0x30);
    memcpy(pose.matrix+12,actorPose+0x10,0x10);
    memcpy(pose.low,actorPose,0x10);
    return NativeTransformToWorldMatrix(pose,world);
}

struct CpuParticleEmitterPrevious
{
    uint64_t epoch=0,actorId=~0ull,particleId=~0ull;
    uintptr_t state=0;
    unsigned wheel=0;
    uintptr_t nitro=0,parent=0;
    uint64_t nitroId=~0ull,parentId=~0ull;
    float delta[3]{};
};
// Accessed under g_presentationLock. Replace the cohort at every render frame
// so released emitters cannot accumulate or borrow a later recycled address.
static std::unordered_map<uintptr_t,CpuParticleEmitterPrevious> g_cpuParticlePrevious,g_cpuParticleCurrent;
static LONG64 g_cpuParticleGeneration=-1;
static uint64_t g_cpuParticleEpoch=~0ull;
static bool PrepareCpuParticleEmitter(uintptr_t emitter,uint8_t* copy)
{
    if (!CpuInterpolationEnabled() || !g_presentationActive.load()) return false;
    PresentationLock lock(&g_presentationLock);
    const auto frame=g_pendingCpuSnapshot;
    if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || !CpuPublishedFrameMatches(*frame) ||
        frame->generation!=ReadI64(g_callbackData+DataFrameGenerationOffset)) return false;
    if (g_cpuParticleEpoch!=frame->epoch || g_cpuParticleGeneration!=frame->generation)
    {
        if (g_cpuParticleEpoch==frame->epoch && g_cpuParticleGeneration+1==frame->generation)
            g_cpuParticlePrevious.swap(g_cpuParticleCurrent);
        else g_cpuParticlePrevious.clear();
        g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=frame->generation; g_cpuParticleEpoch=frame->epoch;
    }
    const auto found=frame->particleEmitters.find(emitter);
    if (found==frame->particleEmitters.end() || found->second.ambiguous) return false;
    const auto& sample=found->second;
    if (!ValidateCpuParticleEmitter(*frame,sample)) return false;
    uintptr_t state=0,table=0;
    if (!SafeCopyFrom(emitter,copy,0x150)) return false;
    memcpy(&table,copy,8);
    if (table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva)) return false;
    uintptr_t flags=0; uint8_t local=0;
    memcpy(&flags,copy+0x130,8);
    if (!flags || !SafeRead(flags+1,&local) || local) return false;
    memcpy(&state,copy+0x60,8);
    unsigned mode=0; float delay=0; uint8_t active=0;
    memcpy(&mode,copy+0x1c,4); memcpy(&delay,copy+0x13c,4);
    if (state!=sample.state || mode!=1 || !Finite(delay) || delay>0 || !SafeRead(state+0xd0,&active) || !active) return false;
    // Local-space particles keep their native simulation coordinates.
    float selectedDelta[3];
    if (sample.nitro)
    {
        if (!SelectCpuNosEmitterDelta(*frame,sample,copy,selectedDelta)) return false;
    }
    else if (!SelectCpuTyreEmitterDelta(*frame,sample,copy,selectedDelta)) return false;
    const auto previous=g_cpuParticlePrevious.find(emitter);
    const float* priorDelta=selectedDelta;
    if (previous!=g_cpuParticlePrevious.end() && previous->second.epoch==frame->epoch &&
        previous->second.actorId==sample.actorId && previous->second.particleId==sample.particleId && previous->second.state==state && previous->second.wheel==sample.wheel &&
        previous->second.nitro==sample.nitro && previous->second.nitroId==sample.nitroId && previous->second.parent==sample.parent && previous->second.parentId==sample.parentId)
        priorDelta=previous->second.delta;
    for (unsigned a=0;a<3;++a)
    {
        float current=0,prior=0; memcpy(&current,copy+0x50+a*4,4); memcpy(&prior,copy+0xe0+a*4,4);
        current+=selectedDelta[a]; prior+=priorDelta[a];
        if (!Finite(current) || !Finite(prior)) return false;
        memcpy(copy+0x50+a*4,&current,4); memcpy(copy+0xe0+a*4,&prior,4);
    }
    if (!sample.nitro) RecordCpuTyreEmitterDelivery(sample,copy);
    CpuParticleEmitterPrevious history; history.epoch=frame->epoch;
    history.actorId=sample.actorId; history.particleId=sample.particleId; history.state=state; history.wheel=sample.wheel;
    history.nitro=sample.nitro; history.nitroId=sample.nitroId; history.parent=sample.parent; history.parentId=sample.parentId;
    memcpy(history.delta,selectedDelta,sizeof(history.delta)); g_cpuParticleCurrent.emplace(emitter,history);
    return true;
}
static void __fastcall CpuParticleEmitterHook(uintptr_t emitter,float dt)
{
    alignas(16) uint8_t copy[0x150]; bool prepared=false;
    if (Finite(dt) && dt>0) { try { prepared=PrepareCpuParticleEmitter(emitter,copy); } catch (...) {} }
    // In the admitted branch 166B1A0 only writes simulation state and queues
    // state/configuration pointers, never this emitter pointer. Its other branch
    // decrements the real delay timer and must retain the native object.
    g_cpuParticleEmitterOriginal(prepared ? uintptr_t(copy) : emitter,dt);
}
static bool InstallCpuParticleEmitterHook()
{
    static const uint8_t signature[]={0xf3,0x0f,0x11,0x4c,0x24,0x10,0x4c,0x8b,0xdc,0x48,0x81,0xec,0x18,0x01,0x00,0x00};
    const uintptr_t target=GameBuild::At(g_gameModuleBase,0x166b1a0); uint8_t actual[sizeof(signature)];
    if (!target || !GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) || !SafeCopyFrom(target,actual,sizeof(actual)) ||
        !GameBuild::Matches(0x166b1a0,actual,signature,sizeof(signature)) ||
        MH_CreateHook(reinterpret_cast<void*>(target),reinterpret_cast<void*>(&CpuParticleEmitterHook),reinterpret_cast<void**>(&g_cpuParticleEmitterOriginal))!=MH_OK) return false;
    if (MH_EnableHook(reinterpret_cast<void*>(target))!=MH_OK) { MH_RemoveHook(reinterpret_cast<void*>(target)); return false; }
    g_cpuParticleEmitterInstalled.store(true,std::memory_order_release);
    InstallCpuSurfaceMotionHook();
    return true;
}
