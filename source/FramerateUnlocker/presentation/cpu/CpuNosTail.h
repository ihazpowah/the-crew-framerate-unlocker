#pragma once

// 166B810's constant unit movement compensation keeps these world-space
// particles attached to the simulation emitter. That emitter was selected
// before the current CPU publication; move the final quad by the remaining
// simulation-to-presentation difference, rather than applying emission twice.
struct CpuNosTailScope
{
    std::shared_ptr<const CpuPresentationSnapshot> frame;
    uintptr_t particles=0;
    unsigned count=0;
    float delta[3]{};
};
static thread_local CpuNosTailScope* g_cpuNosTailScope=nullptr;
static bool CpuNosTailFollowsEmitter(uintptr_t emitter,uintptr_t state)
{
    const uintptr_t integration=GameBuild::At(g_gameModuleBase,0x166b810);
    if (!integration) return false;
    uintptr_t operators=0,parameters=0; unsigned count=0,bytes=0;
    float multiplier=0;
    if (!ReadNonNullPointer(emitter+0x68,&operators) || !SafeRead(emitter+0x70,&count) || !count || count>64 ||
        !ReadNonNullPointer(emitter+0x78,&parameters) || !SafeRead(emitter+0x80,&bytes) || bytes<4 ||
        !SafeRead(state+0x174,&multiplier) || multiplier!=1.f) return false;
    bool found=false;
    for (unsigned i=0;i<count;++i)
    {
        const uintptr_t op=operators+size_t(i)*0x90;
        uintptr_t function=0;
        if (!SafeRead(op,&function)) return false;
        if (function!=integration) continue;
        unsigned mode=0,curve=0; float value=0;
        // Admit one unmodified native integration operator with a constant
        // unit displacement curve. Age-dependent/partial/detached trails
        // require different semantics and remain native.
        if (found || !SafeRead(op+0xc,&mode) || mode!=0 || !SafeRead(op+0x48,&curve) || !(curve&0x80000000u)) return false;
        const size_t offset=size_t((curve>>8)&0x7fffff)*4;
        if (offset>bytes-4 || !SafeRead(parameters+offset,&value) || value!=1.f) return false;
        found=true;
    }
    return found;
}
static CpuNosTailScope* PrepareCpuNosTailScope(uintptr_t job)
{
    if (!g_cpuTyreVertexInstalled.load(std::memory_order_acquire) || !g_cpuTyreScalarOriginal || !g_cpuNosRenderInputOriginal ||
        !CpuInterpolationEnabled() || !g_presentationActive.load()) return nullptr;
    try
    {
        const uintptr_t matrix=g_cpuNosRenderInputOriginal(job,1),config=g_cpuNosRenderInputOriginal(job,2);
        uint8_t local=~0u;
        if (matrix<0x20 || !config || !SafeRead(config+1,&local) || local) return nullptr;
        PresentationLock lock(&g_presentationLock);
        const auto frame=g_pendingCpuSnapshot;
        if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || !CpuPublishedFrameMatches(*frame) ||
            frame->generation!=ReadI64(g_callbackData+DataFrameGenerationOffset)) return nullptr;
        const uintptr_t emitter=matrix-0x20;
        const auto found=frame->particleEmitters.find(emitter);
        if (found==frame->particleEmitters.end() || found->second.ambiguous || !found->second.nitro ||
            !ValidateCpuNosEmitter(*frame,found->second)) return nullptr;
        alignas(16) uint8_t copy[0x150]; uintptr_t table=0,state=0,flags=0;
        if (!SafeCopyFrom(emitter,copy,sizeof(copy))) return nullptr;
        memcpy(&table,copy,8); memcpy(&state,copy+0x60,8); memcpy(&flags,copy+0x130,8);
        if (table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) || state!=found->second.state || flags!=config ||
            !CpuNosTailFollowsEmitter(emitter,state)) return nullptr;
        const uintptr_t particles=g_cpuNosRenderInputOriginal(job,0);
        const unsigned count=unsigned(g_cpuTyreScalarOriginal(job,0));
        uintptr_t nativeParticles=0; unsigned nativeCount=0;
        if (!particles || !count || count>CpuTyreParticleNative::maxCount ||
            !SafeRead(state+0xe0,&nativeParticles) || nativeParticles!=particles ||
            !SafeRead(state+0xe8,&nativeCount) || nativeCount!=count) return nullptr;
        float world[16],simulation[3];
        if (!SelectCpuNosRenderWorld(*frame,found->second,copy,world) || !SafeCopyFrom(state+0x30,simulation,sizeof(simulation))) return nullptr;
        auto scope=std::make_unique<CpuNosTailScope>(); scope->frame=frame; scope->particles=particles;
        scope->count=std::min(count,CpuTyreParticleNative::maxRenderedCount);
        for (unsigned a=0;a<3;++a)
        {
            scope->delta[a]=world[12+a]-simulation[a];
            if (!Finite(scope->delta[a]) || std::fabs(scope->delta[a])>10) return nullptr;
        }
        return scope.release();
    }
    catch (...) { return nullptr; }
}
static void FinishCpuNosTailScope(CpuNosTailScope* scope) { delete scope; }
static bool PrepareCpuNosTailVertices(uintptr_t particleData,const float* native,float* copy,uintptr_t caller)
{
    const auto* scope=g_cpuNosTailScope;
    if (!scope || caller!=GameBuild::At(g_gameModuleBase,0x170ea06) || particleData<CpuTyreParticleNative::payloadOffset) return false;
    const uintptr_t particle=particleData-CpuTyreParticleNative::payloadOffset;
    if (particle<scope->particles || (particle-scope->particles)%CpuTyreParticleNative::stride ||
        (particle-scope->particles)/CpuTyreParticleNative::stride>=scope->count) return false;
    CpuTyreParticleRead current;
    if (!ReadCpuTyreParticle(particle,current) || !SafeCopyFrom(uintptr_t(native),copy,64)) return false;
    for (unsigned v=0;v<4;++v) for (unsigned a=0;a<3;++a)
    { copy[v*4+a]+=scope->delta[a]; if (!Finite(copy[v*4+a])) return false; }
    return true;
}
