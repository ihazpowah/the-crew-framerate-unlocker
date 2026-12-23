#pragma once

// 170D110 reads its matrix through 16045C0 and consumes it synchronously.
// Local-space flames use the real emitter matrix, independently of the
// simulation state populated by 166B1A0. Keep the replacement private to one
// job invocation; never publish stack storage into the queued job descriptor.
using CpuParticleRenderJobFn=void(__fastcall*)(uintptr_t);
using CpuParticleInputFn=uintptr_t(__fastcall*)(uintptr_t,unsigned);
static CpuParticleRenderJobFn g_cpuNosRenderJobOriginal=nullptr;
static CpuParticleInputFn g_cpuNosRenderInputOriginal=nullptr;
static CpuParticleInputFn g_cpuNosRenderCameraOriginal=nullptr;
#include "CpuTyreParticles.h"
#include "CpuNosTail.h"
struct CpuNosRenderInput
{
    CpuNosRenderInput* previous;
    uintptr_t job;
    alignas(16) float world[16];
    alignas(16) uint8_t camera[0x160];
};
static thread_local CpuNosRenderInput* g_cpuNosRenderInput=nullptr;

static bool PrepareCpuNosRenderCamera(uintptr_t job,uintptr_t native,uint8_t* copy)
{
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() || !g_cpuNosRenderInputOriginal) return false;
    const uintptr_t matrix=g_cpuNosRenderInputOriginal(job,1),flags=g_cpuNosRenderInputOriginal(job,2);
    uint8_t local=0;
    if (matrix<0x20 || !flags || !SafeRead(flags+1,&local) || local>1) return false;
    PresentationLock lock(&g_presentationLock);
    const auto frame=g_pendingCpuSnapshot;
    if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || !CpuPublishedFrameMatches(*frame) ||
        frame->generation!=ReadI64(g_callbackData+DataFrameGenerationOffset) || !frame->camera.owner || !frame->cameraBlended ||
        !NativeCameraPoseValid(frame->nativeCamera) || !NativeCameraPoseValid(frame->presentedCamera)) return false;
    const auto found=frame->particleEmitters.find(matrix-0x20);
    uintptr_t config=0,state=0,table=0;
    if (found==frame->particleEmitters.end() || found->second.ambiguous || !found->second.nitro ||
        !SafeRead(matrix-0x20+0x130,&config) || config!=flags ||
        !ReadNonNullPointer(matrix-0x20,&table) || table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) ||
        !ReadNonNullPointer(matrix-0x20+0x60,&state) || state!=found->second.state ||
        !ValidateCpuParticleEmitter(*frame,found->second,true) || !SafeCopyFrom(native,copy,0x160)) return false;
    // 170D110 bakes camera-relative vertices using the origin at A0, and
    // culls using the camera position at 80. Both still contain the native
    // camera even when the body and main camera use their presented poses.
    // Tyre smoke retains native camera constants and render matrices; only
    // exhaust uses this camera correction and its local-space matrix correction.
    // Admit only the captured main camera; preserve every other constant.
    double cameraError=0,originError=0;
    for (unsigned a=0;a<3;++a)
    {
        float camera=0,origin=0; memcpy(&camera,copy+0x80+a*4,4); memcpy(&origin,copy+0xa0+a*4,4);
        const double position=double(frame->nativeCamera.high[a])+frame->nativeCamera.low[a];
        if (!Finite(camera) || !Finite(origin)) return false;
        cameraError+=(double(camera)-position)*(double(camera)-position);
        originError+=(double(origin)-position)*(double(origin)-position);
    }
    if (cameraError>.025*.025 || originError>.025*.025) return false;
    for (unsigned a=0;a<3;++a)
    {
        const float position=float(double(frame->presentedCamera.high[a])+frame->presentedCamera.low[a]);
        memcpy(copy+0x80+a*4,&position,4); memcpy(copy+0xa0+a*4,&position,4);
    }
    return true;
}
static uintptr_t CpuSelectNosRenderCamera(uintptr_t job,unsigned index,uintptr_t native,uintptr_t caller)
{
    if (!g_cpuNosRenderInput || g_cpuNosRenderInput->job!=job || index ||
        caller!=GameBuild::At(g_gameModuleBase,0x170d148)) return native;
    try
    {
        if (PrepareCpuNosRenderCamera(job,native,g_cpuNosRenderInput->camera))
            return reinterpret_cast<uintptr_t>(g_cpuNosRenderInput->camera);
    }
    catch (...) {}
    return native;
}
static uintptr_t __fastcall CpuNosRenderCameraHook(uintptr_t job,unsigned index)
{
    const uintptr_t native=g_cpuNosRenderCameraOriginal(job,index);
    return CpuSelectNosRenderCamera(job,index,native,reinterpret_cast<uintptr_t>(_ReturnAddress()));
}

static bool PrepareCpuNosRenderWorld(uintptr_t matrix,float* world)
{
    if (matrix<0x20 || !CpuInterpolationEnabled() || !g_presentationActive.load()) return false;
    PresentationLock lock(&g_presentationLock);
    const auto frame=g_pendingCpuSnapshot;
    if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || !CpuPublishedFrameMatches(*frame) ||
        frame->generation!=ReadI64(g_callbackData+DataFrameGenerationOffset)) return false;
    const uintptr_t emitter=matrix-0x20;
    const auto found=frame->particleEmitters.find(emitter);
    if (found==frame->particleEmitters.end() || found->second.ambiguous || !found->second.nitro) return false;
    const auto& sample=found->second;
    alignas(16) uint8_t copy[0x150]; uintptr_t table=0,state=0,flags=0; uint8_t local=0;
    if (!ValidateCpuNosEmitter(*frame,sample) || !SafeCopyFrom(emitter,copy,sizeof(copy))) return false;
    memcpy(&table,copy,8); memcpy(&state,copy+0x60,8); memcpy(&flags,copy+0x130,8);
    if (table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) || state!=sample.state ||
        !flags || !SafeRead(flags+1,&local) || local!=1) return false;
    // World-space particles already carry their emission correction. Moving
    // their render transform as well would move detached trails twice.
    return SelectCpuNosRenderWorld(*frame,sample,copy,world);
}
static uintptr_t CpuSelectNosRenderInput(uintptr_t job,unsigned index,uintptr_t native,uintptr_t caller)
{
    if (!g_cpuNosRenderInput || g_cpuNosRenderInput->job!=job || index!=1 ||
        caller!=GameBuild::At(g_gameModuleBase,0x170d167)) return native;
    try
    {
        if (PrepareCpuNosRenderWorld(native,g_cpuNosRenderInput->world))
            return reinterpret_cast<uintptr_t>(g_cpuNosRenderInput->world);
    }
    catch (...) {}
    return native;
}
static uintptr_t __fastcall CpuNosRenderInputHook(uintptr_t job,unsigned index)
{
    const uintptr_t native=g_cpuNosRenderInputOriginal(job,index);
    return CpuSelectNosRenderInput(job,index,native,reinterpret_cast<uintptr_t>(_ReturnAddress()));
}
static void __fastcall CpuNosRenderJobHook(uintptr_t job)
{
    CpuNosRenderInput input{}; input.previous=g_cpuNosRenderInput; input.job=job;
    const auto previousParticles=g_cpuTyreParticleScope;
    auto* particles=PrepareCpuTyreParticleScope(job); g_cpuTyreParticleScope=particles;
    const auto previousTail=g_cpuNosTailScope;
    auto* tail=PrepareCpuNosTailScope(job); g_cpuNosTailScope=tail;
    g_cpuNosRenderInput=&input;
    __try { g_cpuNosRenderJobOriginal(job); }
    __finally
    {
        g_cpuNosRenderInput=input.previous;
        g_cpuTyreParticleScope=previousParticles;
        FinishCpuTyreParticleScope(particles);
        g_cpuNosTailScope=previousTail;
        FinishCpuNosTailScope(tail);
    }
}
static bool InstallCpuNosRenderHooks()
{
    static const uint8_t jobSignature[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
    static const uint8_t inputSignature[]={0x48,0x8b,0x01,0x8b,0xd2,0x48,0x8b,0x44,0xd0,0x18,0xc3};
    static const uint8_t cameraSignature[]={0x4c,0x8b,0x01,0x41,0x8b,0x48,0x04,0x41,0x03,0x08,0x03,0xca,0x49,0x8b,0x44,0xc8,0x18,0xc3};
    const uintptr_t job=GameBuild::At(g_gameModuleBase,0x170d110),input=GameBuild::At(g_gameModuleBase,0x16045c0),camera=GameBuild::At(g_gameModuleBase,0x1604620);
    uint8_t actual[32];
    if (!g_cpuParticleEmitterInstalled.load(std::memory_order_acquire) || !job || !input || !camera || !GameBuild::Rva(0x170d167) || !GameBuild::Rva(0x170d148) ||
        !SafeCopyFrom(job,actual,sizeof(jobSignature)) || !GameBuild::Matches(0x170d110,actual,jobSignature,sizeof(jobSignature)) ||
        !SafeCopyFrom(input,actual,sizeof(inputSignature)) || !GameBuild::Matches(0x16045c0,actual,inputSignature,sizeof(inputSignature)) ||
        !SafeCopyFrom(camera,actual,sizeof(cameraSignature)) || !GameBuild::Matches(0x1604620,actual,cameraSignature,sizeof(cameraSignature))) return false;
    uint8_t call[5]; int32_t displacement=0;
    const uintptr_t caller=GameBuild::At(g_gameModuleBase,0x170d167);
    if (!SafeCopyFrom(caller-5,call,sizeof(call)) || call[0]!=0xe8) return false;
    memcpy(&displacement,call+1,4);
    if (uintptr_t(intptr_t(caller)+displacement)!=input) return false;
    const uintptr_t cameraCaller=GameBuild::At(g_gameModuleBase,0x170d148);
    if (!SafeCopyFrom(cameraCaller-5,call,sizeof(call)) || call[0]!=0xe8) return false;
    memcpy(&displacement,call+1,4);
    if (uintptr_t(intptr_t(cameraCaller)+displacement)!=camera) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(job),reinterpret_cast<void*>(&CpuNosRenderJobHook),reinterpret_cast<void**>(&g_cpuNosRenderJobOriginal))!=MH_OK) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(input),reinterpret_cast<void*>(&CpuNosRenderInputHook),reinterpret_cast<void**>(&g_cpuNosRenderInputOriginal))!=MH_OK)
    { MH_RemoveHook(reinterpret_cast<void*>(job)); return false; }
    if (MH_CreateHook(reinterpret_cast<void*>(camera),reinterpret_cast<void*>(&CpuNosRenderCameraHook),reinterpret_cast<void**>(&g_cpuNosRenderCameraOriginal))!=MH_OK)
    { MH_RemoveHook(reinterpret_cast<void*>(input)); MH_RemoveHook(reinterpret_cast<void*>(job)); return false; }
    if (MH_QueueEnableHook(reinterpret_cast<void*>(job))==MH_OK &&
        MH_QueueEnableHook(reinterpret_cast<void*>(input))==MH_OK &&
        MH_QueueEnableHook(reinterpret_cast<void*>(camera))==MH_OK && MH_ApplyQueued()==MH_OK)
    {
        // Optional tyre delivery must not disable the installed exhaust hooks.
        InstallCpuTyreVertexHook();
        return true;
    }
    MH_DisableHook(reinterpret_cast<void*>(camera)); MH_DisableHook(reinterpret_cast<void*>(input)); MH_DisableHook(reinterpret_cast<void*>(job));
    MH_RemoveHook(reinterpret_cast<void*>(camera)); MH_RemoveHook(reinterpret_cast<void*>(input)); MH_RemoveHook(reinterpret_cast<void*>(job));
    return false;
}
