#pragma once

// Included inside IntegratedController by CpuInterpolation.h, in dependency order.
using CpuPublishFn=void(__fastcall*)();
using CpuStageFn=void(__fastcall*)(uintptr_t);
using CpuProducerFn=void(__fastcall*)(uintptr_t,float);
using CpuCameraFn=void(__fastcall*)(uintptr_t,uintptr_t,const float*,float);
static CpuPublishFn g_cpuPublishOriginal=nullptr, g_cpuAlternatePublishOriginal=nullptr;
static CpuStageFn g_cpuRendererOriginal=nullptr, g_cpuFamiliesOriginal=nullptr;
static CpuProducerFn g_cpuProducerOriginal=nullptr;
static CpuProducerFn g_cpuPropProducerOriginal=nullptr;
static CpuCameraFn g_cpuCameraOriginal=nullptr;
using CpuVehicleCtorFn=uintptr_t(__fastcall*)(uintptr_t);
using CpuVehicleDtorFn=void(__fastcall*)(uintptr_t);
static CpuVehicleCtorFn g_cpuVehicleCtorOriginal=nullptr, g_cpuBodyGetterOriginal=nullptr;
static CpuVehicleDtorFn g_cpuVehicleDtorOriginal=nullptr;
static CpuVehicleDtorFn g_cpuActorDtorOriginal=nullptr,g_cpuPropComponentDtorOriginal=nullptr;
static CpuProducerFn g_cpuCharacterProducerOriginal=nullptr;
using CpuRibbonBuildFn=uintptr_t(__fastcall*)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static CpuRibbonBuildFn g_cpuRibbonBuildOriginal=nullptr;
static void __fastcall CpuPropProducerHook(uintptr_t component,float dt)
{
    g_cpuPropProducerOriginal(component,dt);

    // Observe original endpoints only. Publication capture remains after the
    // joined producers, never in this worker callback.
    try { PresentationLock lock(&g_presentationLock); CpuObserveProp(component); } catch (...) {}
}
// Every admitted prop and character destructor tail-calls this shared destructor,
// which deletes the components. Derived cleanup before it leaves capture's fields alone.
static void __fastcall CpuActorDtorHook(uintptr_t actor)
{
    { PresentationLock lock(&g_presentationLock); CpuForgetPropActor(actor); CpuForgetCharacter(actor); }
    g_cpuActorDtorOriginal(actor);
}
static void __fastcall CpuPropComponentDtorHook(uintptr_t component)
{
    {
        PresentationLock lock(&g_presentationLock);
        const auto found=g_propLifetimes.find(component);
        if (found!=g_propLifetimes.end())
        { CpuRetireOwner({found->second.actor,component,found->second.actorId},true); g_propLifetimes.erase(found); }
    }
    g_cpuPropComponentDtorOriginal(component);
}
static void __fastcall CpuCharacterProducerHook(uintptr_t component,float dt)
{
    g_cpuCharacterProducerOriginal(component,dt);
    uintptr_t actor=0; uint64_t id=~0ull;
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() ||
        !ReadNonNullPointer(component+0x18,&actor) || !CpuIndependentCharacter(actor,&id)) return;
    try { PresentationLock lock(&g_presentationLock); CpuObserveCharacter(actor,id); } catch (...) {}
}
static uintptr_t __fastcall CpuRibbonBuildHook(uintptr_t ribbon,uintptr_t owner,uintptr_t segments,uintptr_t flags,uintptr_t extra)
{
    const uintptr_t result=g_cpuRibbonBuildOriginal(ribbon,owner,segments,flags,extra);
    if (CpuInterpolationEnabled() && g_presentationActive.load())
    { PresentationLock lock(&g_presentationLock); CpuObserveRibbonBuild(ribbon,uint32_t(segments)); }
    return result;
}
static uintptr_t __fastcall CpuVehicleCtorHook(uintptr_t actor)
{
    const uintptr_t result=g_cpuVehicleCtorOriginal(actor);
    try
    {
        PresentationLock lock(&g_presentationLock);
        if (result)
        {
            const auto found=g_vehicleLifetimes.find(result);
            if (found!=g_vehicleLifetimes.end()) CpuRetireOwner({result,0,found->second.actorId});
            g_vehicleLifetimes[result]={};
        }
    }
    catch (...) {}
    return result;
}
static void __fastcall CpuVehicleDtorHook(uintptr_t actor)
{
    {
        PresentationLock lock(&g_presentationLock);
        const auto found=g_vehicleLifetimes.find(actor);
        if (found!=g_vehicleLifetimes.end())
        { CpuRetireOwner({actor,0,found->second.actorId}); g_vehicleLifetimes.erase(found); }
    }
    g_cpuVehicleDtorOriginal(actor);
}
static uintptr_t __fastcall CpuBodyGetterHook(uintptr_t puzzle)
{
    const uintptr_t model=g_cpuBodyGetterOriginal(puzzle);
    uintptr_t actor=0; uint64_t actorId=~0ull, modelId=~0ull;
    if (model && ReadNonNullPointer(puzzle+0x18,&actor) && CpuVehicleActor(actor,&actorId) &&
        SafeRead(model+8,&modelId) && modelId!=~0ull)
    {
        try
        {
            PresentationLock lock(&g_presentationLock);
            if (auto* record=CpuRememberVehicle(actor,actorId))
            { record->puzzle=puzzle; record->body=model; record->bodyId=modelId; }
        }
        catch (...) {}
    }
    return model;
}

static void __fastcall CpuProducerHook(uintptr_t component,float dt)
{
    g_cpuProducerOriginal(component,dt); UCENSUS_ADD(ProducerCalls);

    uintptr_t actor=0, cached=0, table=0; uint64_t id=~0ull;
    if (ReadNonNullPointer(component+0x18,&actor) && ReadNonNullPointer(component+0x1bd0,&cached) && actor==cached &&
        ReadNonNullPointer(component,&table) && CpuVehicleActor(actor,&id))
    {
        try
        {
            PresentationLock lock(&g_presentationLock);
            if (auto* record=CpuRememberVehicle(actor,id))
            { record->component=component; record->componentTable=table; }
        }
        catch (...) {}
    }
    if (!CpuInterpolationEnabled() || !g_presentationActive.load()) return;
    SelectedVehicleBinding binding;
    if (!ReadSelectedVehicleBinding(component,&binding)) return;
    PresentationLock lock(&g_presentationLock);
    if (binding.actorId!=g_selectedVehicleBinding.actorId || binding.physics!=g_selectedVehicleBinding.physics)
    { g_cpuVehicleRootHistory.clear(); g_cpuTransformHistory.clear(); g_cpuPaletteHistory.clear(); g_cpuWheelHistory.clear(); g_cpuPresentationEpoch.fetch_add(1); g_pendingCpuSnapshot.reset(); }
    g_selectedVehicleBinding=binding;
}

static void CaptureCpuPublication()
{
    // Both branches at 0x3D0343/0x3D034A follow the producer join at
    // 0x3D0313. Renderer modes select different wrappers; cover both.
    EndCpuFrameInputs();
    if (CpuInterpolationEnabled() && g_presentationActive.load() && g_callbackData)
    {
        try { CaptureCpuFrame(); }
        catch (...) { PresentationLock lock(&g_presentationLock); g_pendingCpuSnapshot.reset(); }
    }
}
static void InvokeCpuPublication(CpuPublishFn original)
{
    CaptureCpuPublication();
    original();
}
static void __fastcall CpuPublishHook() {InvokeCpuPublication(g_cpuPublishOriginal);}
static void __fastcall CpuAlternatePublishHook() {InvokeCpuPublication(g_cpuAlternatePublishOriginal);}
static void InvokeCpuRenderer(uintptr_t owner)
{
    __try { g_cpuRendererOriginal(owner); }
    __finally { g_renderCpuSnapshot.reset(); g_inCpuRenderScope=false; }
}
static void __fastcall CpuRendererHook(uintptr_t owner)
{
    if (g_inCpuRenderScope) { g_cpuRendererOriginal(owner); return; }
    g_inCpuRenderScope=true; InvokeCpuRenderer(owner);
}
static void __fastcall CpuFamiliesHook(uintptr_t manager)
{
    if (g_inCpuRenderScope)
    {
        PresentationLock lock(&g_presentationLock);
        if (!CpuInterpolationEnabled() || !g_presentationActive.load()) g_renderCpuSnapshot.reset();
        else if (g_pendingCpuSnapshot && CpuPublishedFrameMatches(*g_pendingCpuSnapshot)) g_renderCpuSnapshot=g_pendingCpuSnapshot;
        else if (g_renderCpuSnapshot && !CpuPublishedFrameMatches(*g_renderCpuSnapshot)) g_renderCpuSnapshot.reset();
    }
    g_cpuFamiliesOriginal(manager);
}
static bool CpuFrameCurrent()
{ return CpuInterpolationEnabled() && g_presentationActive.load() && g_inCpuRenderScope && g_renderCpuSnapshot && g_renderCpuSnapshot->epoch==g_cpuPresentationEpoch.load(); }
static bool ReadCpuFrameClock(PresentationFrameClock* clock)
{
    if (!CpuFrameCurrent()) return false;
    *clock=g_renderCpuSnapshot->clock; return true;
}
// Called under g_presentationLock from native provider consumption, including worker threads
// before the camera builder callback. The immutable selected camera is already
// known after producer join; validate its published resource and native bytes.
static bool ReadCpuPresentedCamera(LONG64 generation,LONG64 tick,float* world)
{
    if (!CpuInterpolationEnabled() || !g_presentationActive.load()) return false;
    PresentationLock lock(&g_presentationLock);
    const auto frame=g_inCpuRenderScope ? g_renderCpuSnapshot : g_pendingCpuSnapshot;
    if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || frame->clock.generation!=generation ||
        frame->clock.tick!=tick || !frame->camera.owner ||
        (!g_inCpuRenderScope && !CpuPublishedFrameMatches(*frame))) return false;
    const auto& pose=frame->cameraBlended ? frame->presentedCamera : frame->nativeCamera;
    if (!NativeCameraPoseValid(pose)) return false;
    CameraPoseToWorldMatrix(pose,world); return true;
}
static bool PrepareCpuShadowFrame(uintptr_t frame,uint8_t* frameCopy,uint8_t* cameraCopy,float* originCopy)
{
    if (!CpuFrameCurrent() || !g_renderCpuSnapshot->cameraBlended || !g_finalizeShadowCamera) return false;
    uintptr_t camera=0,origin=0;
    if (!SafeCopyFrom(frame,frameCopy,0x110)) return false;
    memcpy(&camera,frameCopy+0x18,8); memcpy(&origin,frameCopy+0x20,8);
    if (!camera || !origin || !SafeCopyFrom(camera,cameraCopy,0x5c0) ||
        !SafeCopyFrom(origin,originCopy,0x20)) return false;
    // Already presented cameras need no second camera/origin displacement.
    // Only an exact native main-camera input may be replaced by this frame's
    // selected pose; unrelated shadow views remain native.
    if (memcmp(cameraCopy,&g_renderCpuSnapshot->nativeCamera,sizeof(NativeCameraPose))) return false;
    unsigned projection=0; memcpy(&projection,cameraCopy+0x48,4);
    if (projection) return false;
    for (int a=0;a<3;++a)
    {
        const auto& native=g_renderCpuSnapshot->nativeCamera; const auto& presented=g_renderCpuSnapshot->presentedCamera;
        const double delta=double(presented.high[a])+presented.low[a]-double(native.high[a])-native.low[a];
        if (!Finite(originCopy[a]) || !Finite(originCopy[4+a])) return false;
        originCopy[4+a]=float(double(originCopy[4+a])+delta);
        if (!Finite(originCopy[4+a])) return false;
    }
    memcpy(cameraCopy,&g_renderCpuSnapshot->presentedCamera,sizeof(NativeCameraPose));
    g_finalizeShadowCamera(uintptr_t(cameraCopy));
    camera=uintptr_t(cameraCopy); origin=uintptr_t(originCopy);
    memcpy(frameCopy+0x18,&camera,8); memcpy(frameCopy+0x20,&origin,8);
    return true;
}

using CpuReadFn=uintptr_t(__fastcall*)(uintptr_t,const uint64_t*);
static CpuReadFn g_cpuTransformReadOriginal=nullptr;
// The audited synchronous copies, as return addresses of their direct CALLs to the resource
// read 0x17378B0. The game has 369 direct calls to it; only these may receive frame-owned
// memory, so only these CALLs are redirected (each to its CpuTransformReadSite helper) and every
// other caller runs the native read with no hook in its path.
static constexpr uintptr_t CpuTransformReadSites[]={0x170039a,0x1700c4b,0x16f8170,0x16f8e3a,0x16dcfe1,0x16a67b7,0x16f9dbe};
static uintptr_t CpuNativeRead(uintptr_t root,const uint64_t* handle)
{
    return (g_cpuTransformReadOriginal ? g_cpuTransformReadOriginal :
        reinterpret_cast<CpuReadFn>(GameBuild::At(g_gameModuleBase, 0x17378b0)))(root,handle);
}
// Guarded in-place comparison of a native resource's full extent against its
// captured bytes; any fault reports a mismatch.
template<size_t Size,size_t Offset,size_t Bytes>
static bool CpuNativeMatches(uintptr_t native,const void* captured)
{
    __try
    {
        (void)*reinterpret_cast<const volatile uint8_t*>(native);
        (void)*reinterpret_cast<const volatile uint8_t*>(native+Size-1);
        return memcmp(reinterpret_cast<const void*>(native+Offset),captured,Bytes)==0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static uintptr_t CpuSelectTransform(uintptr_t root,const uint64_t* handle,uintptr_t native)
{

    uint64_t value=0; UCENSUS_ADD(ProviderReads);
    if (!CpuFrameCurrent() ||
        !SafeRead(reinterpret_cast<uintptr_t>(handle),&value)) return native;
    if (root==GameBuild::At(g_gameModuleBase, CpuWheelRootRva))
    {
        const auto found=g_renderCpuSnapshot->byWheel.find(value);
        if (found==g_renderCpuSnapshot->byWheel.end()) return native;
        const auto& sample=g_renderCpuSnapshot->wheels[found->second];
        if (sample.blended && CpuResource(root,value,false)==native &&
            CpuNativeMatches<sizeof(CpuWheelResource),0,sizeof(CpuWheelResource)>(native,&sample.native))
            return reinterpret_cast<uintptr_t>(&sample.presented);
        return native;
    }
    if (root!=GameBuild::At(g_gameModuleBase, 0x26db030)) return native;
    const auto found=g_renderCpuSnapshot->byTransform.find(value);
    if (found==g_renderCpuSnapshot->byTransform.end()) return native;
    const auto& sample=g_renderCpuSnapshot->transforms[found->second];
    if (sample.blended && CpuResource(root,value,false)==native &&
        CpuNativeMatches<sizeof(NativeTransformResource),offsetof(NativeTransformResource,matrix),0x50>(native,sample.native.matrix))
    { UCENSUS_ADD(ProviderPrivate); return reinterpret_cast<uintptr_t>(&sample.presented); }
    return native;
}
// Guarded comparison of the leading vertices the private mesh leaves unchanged.
static bool CpuRibbonNativeMatches(uintptr_t native,const CpuRibbonVertex* presented,size_t count)
{
    __try { return !memcmp(reinterpret_cast<const void*>(native),presented,count*sizeof(CpuRibbonVertex)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static uintptr_t CpuSelectRibbon(uintptr_t root,const uint64_t* handle,uintptr_t native)
{
    uint64_t value=0;
    if (!CpuFrameCurrent() || !SafeRead(reinterpret_cast<uintptr_t>(handle),&value)) return native;
    for (const auto& sample:g_renderCpuSnapshot->ribbons)
    {
        if (sample.handle!=value) continue;
        uintptr_t vertices=0; uint32_t count=0;
        if (sample.object!=native || CpuResource(root,value,false)!=native ||
            !SafeRead(native+8,&vertices) || vertices!=sample.vertices || !SafeRead(native+0x10,&count) || count!=sample.count ||
            !CpuRibbonNativeMatches(vertices,g_renderCpuSnapshot->ribbonVertices.data()+sample.offset,sample.unchanged)) return native;
        return reinterpret_cast<uintptr_t>(sample.mesh);
    }
    return native;
}
static uintptr_t CpuReadForCanonicalCaller(uintptr_t root,const uint64_t* handle,uintptr_t canonical)
{
    const uintptr_t native=CpuNativeRead(root,handle);
    // Audited synchronous copies only. Other resolver callers may retain the
    // native resource pointer, so they must never receive frame-owned memory.
    switch (canonical)
    {
    case 0x170039a: case 0x1700c4b: case 0x16f8170: case 0x16f8e3a: case 0x16dcfe1:
        return root==GameBuild::At(g_gameModuleBase, 0x26db030) ? CpuSelectTransform(root,handle,native) : native;
    case 0x16a67b7:
        return root==GameBuild::At(g_gameModuleBase, CpuWheelRootRva) ? CpuSelectTransform(root,handle,native) : native;
    case 0x16f9dbe:
        return root==GameBuild::At(g_gameModuleBase, CpuRibbonRootRva) ? CpuSelectRibbon(root,handle,native) : native;
    default: return native;
    }
}
static uintptr_t CpuReadForWriter(uintptr_t root,const uint64_t* handle,uintptr_t caller)
{ return CpuReadForCanonicalCaller(root,handle,GameBuild::Canonical(caller-g_gameModuleBase)); }
// Entered from each audited CALL's stub, which names the site.
template <size_t Site>
static uintptr_t __fastcall CpuTransformReadSite(uintptr_t root,const uint64_t* handle)
{ return CpuReadForCanonicalCaller(root,handle,CpuTransformReadSites[Site]); }
template <size_t... Sites>
static constexpr std::array<CpuReadFn,sizeof...(Sites)> MakeCpuTransformReadSites(std::index_sequence<Sites...>)
{ return {&CpuTransformReadSite<Sites>...}; }
static const std::array<CpuReadFn,std::size(CpuTransformReadSites)> g_cpuTransformReadSiteHelpers=
    MakeCpuTransformReadSites(std::make_index_sequence<std::size(CpuTransformReadSites)>{});
extern "C" uintptr_t WINAPI ResolveCpuTransformSource(uintptr_t root,const uint64_t* handle,uintptr_t outer)
{
    const uintptr_t native=CpuNativeRead(root,handle);
    return root==GameBuild::At(g_gameModuleBase, 0x26db030) ? CpuSelectTransform(root,handle,native) : native;
}
extern "C" uintptr_t WINAPI ResolveCpuPaletteSource(uintptr_t root,const uint64_t* handle,uintptr_t outer)
{

    const uintptr_t native=CpuNativeRead(root,handle);
    uint64_t value=0;
    if (!CpuFrameCurrent() || root!=GameBuild::At(g_gameModuleBase, CpuPaletteRootRva) ||
        !SafeRead(reinterpret_cast<uintptr_t>(handle),&value)) return native;
    const auto found=g_renderCpuSnapshot->byPalette.find(value);
    if (found==g_renderCpuSnapshot->byPalette.end() || CpuResource(root,value,false)!=native) return native;
    const auto& sample=g_renderCpuSnapshot->palettes[found->second];
    CpuPaletteResource confirm;
    if (!SafeCopyFrom(native,&confirm,sizeof(confirm)) || confirm.count!=sample.native.size() ||
        confirm.matrices!=sample.resource.matrices) return native;
    for (size_t i=0;i<sample.native.size();++i)
    {
        CpuBoneMatrix bone;
        if (!SafeCopyFrom(confirm.matrices+i*sizeof(bone),&bone,sizeof(bone)) ||
            memcmp(&bone,&sample.native[i],sizeof(bone))) return native;
    }
    // 0x16A3F80 consumes the object synchronously and copies its matrices; no
    // pointer escapes. Its input descriptor is thread-local, its data immutable.
    static thread_local CpuPaletteResource input;
    input=confirm; input.matrices=reinterpret_cast<uintptr_t>(sample.presented.data());
    return reinterpret_cast<uintptr_t>(&input);
}
static bool PrepareCpuCameraPacket(uintptr_t packet,uint8_t* copy)
{
    if (!CpuInterpolationEnabled() || !g_presentationActive.load()) return false;
    PresentationLock lock(&g_presentationLock);
    // The main-view camera is built on the producer thread after publication,
    // before renderer snapshot latching. Keep an already latched frame;
    // otherwise admit only the current, fully published camera.
    const bool latched=g_inCpuRenderScope && bool(g_renderCpuSnapshot);
    const auto frame=latched ? g_renderCpuSnapshot : g_pendingCpuSnapshot;
    if (!frame || frame->epoch!=g_cpuPresentationEpoch.load() || !frame->camera.owner ||
        !frame->cameraBlended || !NativeCameraPoseValid(frame->presentedCamera)) return false;
    LONG64 generation=-1;
    if (!latched)
    {
        uint64_t handle=~0ull;
        if (!g_callbackData || frame->generation!=(generation=ReadI64(g_callbackData+DataFrameGenerationOffset)) ||
            !CpuPublishedFrameMatches(*frame) ||
            !SafeRead(frame->camera.owner+0x60,&handle) || handle!=frame->camera.handle) return false;
    }
    if (CpuResource(GameBuild::At(g_gameModuleBase,NativeCameraResourceRootRva),frame->camera.handle,false)!=packet ||
        !SafeCopyFrom(packet,copy,0x60) ||
        memcmp(copy+0x10,&frame->nativeCamera,sizeof(NativeCameraPose)) ||
        (!latched && generation!=ReadI64(g_callbackData+DataFrameGenerationOffset))) return false;
    memcpy(copy+0x10,&frame->presentedCamera,sizeof(NativeCameraPose));
    return true;
}
static void __fastcall CpuCameraHook(uintptr_t packet,uintptr_t camera,const float* viewport,float aspectScale)
{
    alignas(16) uint8_t copy[0x60];
    const uintptr_t input=PrepareCpuCameraPacket(packet,copy) ? reinterpret_cast<uintptr_t>(copy) : packet;
    g_cpuCameraOriginal(input,camera,viewport,aspectScale);
}
