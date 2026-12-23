#pragma once

// Final world-position presentation. Native simulation, billboard size/spin,
// colour, UV animation and camera-relative conversion remain native.
using CpuTyreVertexFn=void(__fastcall*)(uintptr_t,const float*,const float*,uintptr_t,uintptr_t,const float*);
static CpuTyreVertexFn g_cpuTyreVertexOriginal=nullptr;
static CpuParticleInputFn g_cpuTyreScalarOriginal=nullptr;
static std::atomic<bool> g_cpuTyreVertexInstalled{false};
namespace CpuTyreParticleNative
{
constexpr size_t stride=0xc0,payloadOffset=0xb0;
constexpr unsigned maxCount=100000,maxRenderedCount=1023;
struct Header { uint32_t id; float age,lifetime; };
static_assert(sizeof(Header)==0xc,"Native particle identity and lifetime layout");
}
struct CpuTyreParticleRead
{
    uint32_t id=0;
    CpuTyreParticlePosition position;
    float rounded[3]{};
};
static bool ReadCpuTyreParticle(uintptr_t particle,CpuTyreParticleRead& out)
{
    CpuTyreParticleNative::Header header;
    float positions[8]; uint32_t confirm=0;
    if (!SafeCopyFrom(particle,&header,sizeof(header)) || (header.id&0x80000000u) ||
        !Finite(header.age) || !Finite(header.lifetime) || header.age<0 || header.lifetime<=0 ||
        !SafeCopyFrom(particle+0x20,positions,sizeof(positions)) ||
        !SafeRead(particle,&confirm) || confirm!=header.id) return false;
    CpuTyreParticleRead selected;
    selected.id=header.id; selected.position.age=header.age; selected.position.lifetime=header.lifetime;
    for (unsigned a=0;a<3;++a)
    {
        if (!Finite(positions[a]) || !Finite(positions[a+4])) return false;
        // Keep the captured pair in double precision. The native quad uses
        // the rounded float sum; its bias is removed only at final delivery.
        selected.position.world[a]=double(positions[a])+double(positions[a+4]);
        selected.rounded[a]=positions[a]+positions[a+4];
        if (!Finite(selected.rounded[a])) return false;
    }
    out=selected;
    return true;
}
// Runs in CaptureCpuFrame alongside model/wheel endpoint observation, after
// producer join and before publication. Native CPU integration has already
// advanced these particles by the render delta, including on zero-substep
// frames. They are presentation-time samples, not physics-endpoint samples:
// interpolating them again at the physics tick's end produces a speed ripple.
// Wheel/emitter attachment interpolation remains upstream of this capture.
static void RetainCpuTyreParticleFrame(CpuPresentationSnapshot& frame)
{
    frame.tyreParticles.clear();
    if (!g_cpuTyreVertexInstalled.load(std::memory_order_acquire)) return;
    for (const auto& item:frame.particleEmitters)
    {
        const auto& sample=item.second;
        uintptr_t config=0,particles=0; unsigned count=0; uint8_t local=~0u;
        if (sample.nitro || sample.ambiguous || !ValidateCpuTyreEmitter(frame,sample,true) ||
            !SafeRead(item.first+0x130,&config) || !config || !SafeRead(config+1,&local) || local) continue;
        if (!SafeRead(sample.state+0xe8,&count) || !count || count>CpuTyreParticleNative::maxCount ||
            !ReadNonNullPointer(sample.state+0xe0,&particles)) continue;
        const unsigned nativeCount=count;
        count=std::min(count,CpuTyreParticleNative::maxRenderedCount);
        CpuTyreParticlePresentation presentation; presentation.state=sample.state; presentation.config=config;
        presentation.points.reserve(count);
        bool duplicate=false;
        for (unsigned i=0;i<count;++i)
        {
            CpuTyreParticleRead selected;
            if (!ReadCpuTyreParticle(particles+size_t(i)*CpuTyreParticleNative::stride,selected)) continue;
            if (!presentation.points.emplace(selected.id,selected.position).second) { duplicate=true; break; }
        }
        uintptr_t confirmParticles=0,confirmState=0; unsigned confirmCount=0;
        if (duplicate || !SafeRead(sample.state+0xe0,&confirmParticles) || confirmParticles!=particles ||
            !SafeRead(sample.state+0xe8,&confirmCount) || confirmCount!=nativeCount ||
            !SafeRead(item.first+0x60,&confirmState) || confirmState!=sample.state) continue;
        frame.tyreParticles.emplace(item.first,std::move(presentation));
    }
}
struct CpuTyreParticleScope
{
    std::shared_ptr<const CpuPresentationSnapshot> frame;
    uintptr_t particles=0;
    unsigned count=0;
    const CpuTyreParticlePresentation* presentation=nullptr;
};
static thread_local CpuTyreParticleScope* g_cpuTyreParticleScope=nullptr;
static CpuTyreParticleScope* PrepareCpuTyreParticleScope(uintptr_t job)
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
            frame->generation!=ReadI64(g_callbackData+DataFrameGenerationOffset) || frame->clock.tick<0 ||
            !std::isfinite(frame->clock.stepSeconds) || frame->clock.stepSeconds<=0) return nullptr;
        const auto found=frame->particleEmitters.find(matrix-0x20);
        uintptr_t state=0,flags=0,table=0;
        if (found==frame->particleEmitters.end() || found->second.nitro || found->second.ambiguous ||
            !ValidateCpuTyreEmitter(*frame,found->second,true) ||
            !SafeRead(matrix-0x20,&table) || table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) ||
            !SafeRead(matrix-0x20+0x60,&state) || state!=found->second.state ||
            !SafeRead(matrix-0x20+0x130,&flags) || flags!=config) return nullptr;
        const uintptr_t particles=g_cpuNosRenderInputOriginal(job,0);
        const unsigned count=unsigned(g_cpuTyreScalarOriginal(job,0)); // Native consumer uses EAX, not the unused high dword.
        if (!particles || !count || count>CpuTyreParticleNative::maxCount) return nullptr;
        const auto selected=frame->tyreParticles.find(matrix-0x20);
        if (selected==frame->tyreParticles.end() || selected->second.state!=state || selected->second.config!=config) return nullptr;
        // The owning snapshot keeps presentation pointers valid for the entire
        // synchronous native job, including nested jobs and SEH unwinding.
        auto scope=std::make_unique<CpuTyreParticleScope>();
        scope->frame=frame;
        scope->particles=particles; scope->count=std::min(count,CpuTyreParticleNative::maxRenderedCount);
        scope->presentation=&selected->second;
        return scope.release();
    }
    catch (...) { return nullptr; }
}
static void FinishCpuTyreParticleScope(CpuTyreParticleScope* value) { delete value; }
static bool PrepareCpuTyreParticleVertices(uintptr_t particleData,const float* native,float* copy,uintptr_t caller)
{
    auto* scope=g_cpuTyreParticleScope;
    if (!scope || caller!=GameBuild::At(g_gameModuleBase,0x170ea06) || particleData<CpuTyreParticleNative::payloadOffset) return false;
    // The fifth native writer argument is this particle's +B0 payload. Match
    // the exact consumed array slot, never proximity or sorted draw order.
    const uintptr_t particle=particleData-CpuTyreParticleNative::payloadOffset;
    if (particle<scope->particles || (particle-scope->particles)%CpuTyreParticleNative::stride ||
        (particle-scope->particles)/CpuTyreParticleNative::stride>=scope->count) return false;
    CpuTyreParticleRead current;
    if (!ReadCpuTyreParticle(particle,current)) return false;
    const auto found=scope->presentation->points.find(current.id);
    if (found==scope->presentation->points.end() ||
        current.position.age<found->second.age || current.position.lifetime!=found->second.lifetime) return false;
    const auto& selected=found->second;
    // Native simulation can advance after capture. Replace its position with
    // the immutable CPU selection; retain only the native quad's shape/bias.
    double delta[3];
    for (unsigned a=0;a<3;++a)
    {
        delta[a]=selected.world[a]-double(current.rounded[a]);
        if (!std::isfinite(delta[a]) || std::fabs(delta[a])>10) return false;
    }
    if (!SafeCopyFrom(uintptr_t(native),copy,64)) return false;
    for (unsigned a=0;a<3;++a) for (unsigned v=0;v<4;++v)
    { copy[v*4+a]+=float(delta[a]); if (!Finite(copy[v*4+a])) return false; }
    return true;
}
static bool PrepareCpuNosTailVertices(uintptr_t,const float*,float*,uintptr_t);
static void __fastcall CpuTyreVertexHook(uintptr_t output,const float* positions,const float* colors,uintptr_t uv,uintptr_t particleData,const float* normals)
{
    alignas(16) float copy[16]; bool prepared=false;
    try
    {
        const uintptr_t caller=uintptr_t(_ReturnAddress());
        prepared=PrepareCpuTyreParticleVertices(particleData,positions,copy,caller) ||
            PrepareCpuNosTailVertices(particleData,positions,copy,caller);
    }
    catch (...) {}
    g_cpuTyreVertexOriginal(output,prepared ? copy : positions,colors,uv,particleData,normals);
}
static bool InstallCpuTyreVertexHook()
{
    static const uint8_t signature[]={0x4c,0x8b,0xdc,0x55,0x49,0x8d,0x6b,0xb1,0x48,0x81,0xec,0xb0,0,0,0,0x41};
    static const uint8_t scalarSignature[]={0x4c,0x8b,0x01,0x41,0x8b,0x48,0x0c,0x41,0x03,0x48,0x08,0x41,0x03,0x48,0x04,0x41};
    const uintptr_t target=GameBuild::At(g_gameModuleBase,0x170eef0),scalar=GameBuild::At(g_gameModuleBase,0x1604600),caller=GameBuild::At(g_gameModuleBase,0x170ea06);
    uint8_t bytes[16],call[5]; int32_t displacement=0;
    if (!target || !scalar || !caller || !SafeCopyFrom(target,bytes,16) || !GameBuild::Matches(0x170eef0,bytes,signature,16) ||
        !SafeCopyFrom(scalar,bytes,16) || !GameBuild::Matches(0x1604600,bytes,scalarSignature,16) ||
        !SafeCopyFrom(caller-5,call,5) || call[0]!=0xe8) return false;
    memcpy(&displacement,call+1,4); if (uintptr_t(intptr_t(caller)+displacement)!=target) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(target),reinterpret_cast<void*>(&CpuTyreVertexHook),reinterpret_cast<void**>(&g_cpuTyreVertexOriginal))!=MH_OK) return false;
    g_cpuTyreScalarOriginal=reinterpret_cast<CpuParticleInputFn>(scalar);
    if (MH_EnableHook(reinterpret_cast<void*>(target))!=MH_OK)
    {
        MH_RemoveHook(reinterpret_cast<void*>(target));
        g_cpuTyreScalarOriginal=nullptr; g_cpuTyreVertexOriginal=nullptr;
        return false;
    }
    g_cpuTyreVertexInstalled.store(true,std::memory_order_release); return true;
}
