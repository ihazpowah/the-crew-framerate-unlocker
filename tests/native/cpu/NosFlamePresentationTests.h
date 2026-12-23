#pragma once
#include "ParticleEmitterTestSupport.h"
namespace NosFlamePresentationTests
{
using namespace IntegratedController;
static void U32(uintptr_t address,unsigned value) { assert(SafeCopyTo(address,&value,4)); }
static uintptr_t renderNative=0;
static CpuParticleInputFn renderCaller=nullptr;
static CpuParticleInputFn cameraCaller=nullptr;
static uintptr_t renderConfig=0,cameraNative=0;
static float renderedWorld[16];
static uint8_t renderedCamera[0x160];
static bool cameraPrivate=false;
static bool renderPrivate=false,raiseRender=false,renderCaught=false;
static void __fastcall RenderInputConsumer(uintptr_t job)
{
    const auto scope=g_cpuNosRenderInput;
    assert(scope && scope->job==job);
    assert(CpuSelectNosRenderInput(job+1,1,renderNative,GameBuild::At(g_gameModuleBase,0x170d167))==renderNative);
    assert(CpuSelectNosRenderInput(job,0,renderNative,GameBuild::At(g_gameModuleBase,0x170d167))==renderNative);
    assert(CpuSelectNosRenderInput(job,1,renderNative,0)==renderNative);
    assert(CpuSelectNosRenderCamera(job+1,0,cameraNative,GameBuild::At(g_gameModuleBase,0x170d148))==cameraNative);
    assert(CpuSelectNosRenderCamera(job,1,cameraNative,GameBuild::At(g_gameModuleBase,0x170d148))==cameraNative);
    assert(CpuSelectNosRenderCamera(job,0,cameraNative,0)==cameraNative);
    const uintptr_t constants=cameraCaller(job,0);
    cameraPrivate=constants!=cameraNative;
    assert(SafeCopyFrom(constants,renderedCamera,sizeof(renderedCamera)));
    const uintptr_t matrix=renderCaller(job,1);
    renderPrivate=matrix!=renderNative;
    assert(SafeCopyFrom(matrix,renderedWorld,sizeof(renderedWorld)));
    if (job==1)
    {
        float saved[16]; memcpy(saved,scope->world,sizeof(saved));
        uint8_t savedCamera[0x160]; memcpy(savedCamera,scope->camera,sizeof(savedCamera));
        CpuNosRenderJobHook(2);
        assert(g_cpuNosRenderInput==scope && !memcmp(saved,scope->world,sizeof(saved)));
        assert(!memcmp(savedCamera,scope->camera,sizeof(savedCamera)));
    }
    if (raiseRender) RaiseException(0xe000ad01,0,0,nullptr);
}
static uintptr_t __fastcall NativeRenderInput(uintptr_t,unsigned index) { return index==2 ? renderConfig : renderNative; }
static uintptr_t __fastcall NativeRenderCamera(uintptr_t,unsigned) { return cameraNative; }
static void RenderWithSeh(uintptr_t job)
{
    __try { CpuNosRenderJobHook(job); }
    __except (GetExceptionCode()==0xe000ad01 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { renderCaught=true; }
}
static void CheckRecordedBodyRounding()
{
    // Live frame 38875: independently interpolated body origins differ below
    // the resolution of the native emitter's world coordinates. The previous
    // fixed 0.1-mm agreement threshold rejected every emitter in this frame.
    const float native0[]={-0.822455764f,0.568828404f,-0.00089876866f,0.f,-0.568758905f,-0.822328508f,0.0170064587f,0.f,0.00893467292f,0.0144982431f,0.999854982f,0.f,30360.f,38966.f,271.f,1.f,0.0228271484f,0.40447998f,0.754058838f,0.f};
    const float presented0[]={-0.822450697f,0.568834901f,-0.00117759872f,0.f,-0.568768859f,-0.822319865f,0.0170803815f,0.f,0.00874755532f,0.0147175565f,0.999853432f,0.f,30360.f,38966.f,271.f,1.f,0.174945548f,0.624109566f,0.754058838f,0.f};
    const float native1[]={-0.822455764f,0.568828404f,-0.00089876866f,0.f,-0.568758905f,-0.822328508f,0.0170064587f,0.f,0.00893467292f,0.0144982431f,0.999854982f,0.f,30360.f,38966.f,271.f,1.f,0.0223292112f,0.404517204f,0.753910422f,0.f};
    const float presented1[]={-0.822450697f,0.568834901f,-0.00117759872f,0.f,-0.568768859f,-0.822319865f,0.0170803815f,0.f,0.00874755532f,0.0147175565f,0.999853432f,0.f,30360.f,38966.f,271.f,1.f,0.175126597f,0.624360442f,0.754484177f,0.f};
    CpuPresentationSnapshot frame;
    for (unsigned i=0;i<2;++i)
    {
        CpuTransformSample body; body.transform=i+26; body.poseIdentity=200; body.owner={1,0,100}; body.blended=true;
        memcpy(body.native.matrix,i ? native1 : native0,0x50);
        memcpy(body.presented.matrix,i ? presented1 : presented0,0x50);
        frame.transforms.push_back(body);
    }
    CpuParticleEmitterSample attachment; attachment.actor=1; attachment.actorId=100; attachment.parentId=200;
    attachment.nativeWorld[12]=30361.5156f;
    attachment.nativeWorld[13]=38967.8242f;
    attachment.nativeWorld[14]=271.849152f;
    float nativeWorld[16],presentedWorld[16],expected[3],sibling[3];
    for (unsigned i=0;i<2;++i)
    {
        assert(NativeTransformToWorldMatrix(frame.transforms[i].native,nativeWorld));
        assert(NativeTransformToWorldMatrix(frame.transforms[i].presented,presentedWorld));
        assert(CpuNosPointDelta(nativeWorld,presentedWorld,attachment.nativeWorld+12,i ? sibling : expected));
    }
    float difference=0;
    for (unsigned a=0;a<3;++a) difference=std::max(difference,std::fabs(expected[a]-sibling[a]));
    assert(difference>1e-4f && difference<.002f);
    assert(CpuNosBodyDelta(frame,attachment) && attachment.transformHandle==26);
    frame.transforms[1].presented.low[0]+=.25f;
    assert(!CpuNosBodyDelta(frame,attachment));
}
#include "NosDamagedMountTests.h"
#include "NosTailPresentationTests.h"
static void Check()
{
    CheckRecordedBodyRounding();
    const auto oldBase=g_gameModuleBase,oldData=g_callbackData;
    const bool installed=g_cpuInterpolationHooksInstalled.exchange(true),active=g_presentationActive.exchange(true),high=g_highFpsPresentationEnabled.exchange(true),smoke=g_cpuParticleEmitterInstalled.exchange(true);
    const auto original=g_cpuParticleEmitterOriginal;
    const auto renderOriginal=g_cpuNosRenderJobOriginal; const auto inputOriginal=g_cpuNosRenderInputOriginal;
    const auto cameraOriginal=g_cpuNosRenderCameraOriginal;
    const auto oldRenderInput=g_cpuNosRenderInput;
    auto* image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x2ca0000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)); assert(image); g_gameModuleBase=uintptr_t(image);
    alignas(16) uint8_t actor[0x190]{},body[0x2b0]{},nitro[0x470]{},particle[0x3b8]{},emitter[0x150]{},state[0x180]{},data[0x1000]{},renderFlags[0x20]{};
    alignas(16) uint8_t actorBinding[0xc8]{},bodyBinding[0xc8]{},nitroBinding[0xc8]{},reference[0x18]{};
    const uintptr_t a=uintptr_t(actor),b=uintptr_t(body),n=uintptr_t(nitro),p=uintptr_t(particle),e=uintptr_t(emitter);
    uintptr_t bodyChildren[]={n},actorChildren[]={b},emitters[]={e};
    const auto bind=[&](uintptr_t object,uintptr_t binding,uintptr_t parent,uintptr_t children,unsigned count)
    { WritePtr(object+0x188,binding); WritePtr(binding,g_gameModuleBase+0x205db40); WritePtr(binding+0xa0,object); WritePtr(binding+0xa8,parent); WritePtr(binding+0xb8,children); U32(binding+0xc0,count); };
    bind(a,uintptr_t(actorBinding),0,uintptr_t(actorChildren),1); bind(b,uintptr_t(bodyBinding),a,uintptr_t(bodyChildren),1); bind(n,uintptr_t(nitroBinding),b,0,0);
    WritePtr(a+8,100); WritePtr(b+8,200); WritePtr(n+8,300); WritePtr(p+8,400); WritePtr(n,g_gameModuleBase+CpuNitroActorVtableRva);
    WritePtr(n+0x370,uintptr_t(reference)); U32(n+0x378,1); WritePtr(uintptr_t(reference),400); WritePtr(uintptr_t(reference)+8,p);
    WritePtr(p+0x3a8,uintptr_t(emitters)); U32(p+0x3b0,1); WritePtr(e,g_gameModuleBase+CpuParticleEmitterVtableRva); U32(e+0x1c,1); WritePtr(e+0x60,uintptr_t(state)); state[0xd0]=1;
    WritePtr(e+0x130,uintptr_t(renderFlags));
    float emitterWorld[16]{}; emitterWorld[0]=emitterWorld[5]=emitterWorld[10]=emitterWorld[15]=1; emitterWorld[12]=1002;
    memcpy(emitter+0x20,emitterWorld,64); memcpy(emitter+0xe0,emitterWorld+12,12);
    NativeTransformResource native{}; native.matrix[0]=native.matrix[5]=native.matrix[10]=native.matrix[15]=1; native.matrix[12]=1000;
    memcpy(body+0x240,native.low,16); memcpy(body+0x250,native.matrix+12,16); memcpy(body+0x260,native.matrix,0x30);
    float parentWorld[16],presentedWorld[16]; assert(NativeTransformToWorldMatrix(native,parentWorld)); memcpy(presentedWorld,parentWorld,64);
    // The exhaust point is two metres along local X. A quarter-turn and one
    // metre of body translation place it at (1001,2,0), not at (1003,0,0).
    presentedWorld[0]=presentedWorld[5]=0; presentedWorld[1]=-1; presentedWorld[4]=1;
    WriteWorldSplitTranslation(presentedWorld,0,1001,0);
    CpuTransformSample transform; transform.transform=uint64_t(7)<<32; transform.poseIdentity=200; transform.owner={a,0,100}; transform.native=native;
    transform.presented=WorldMatrixToNativeTransform(native,presentedWorld); transform.blended=true;
    CpuInterpolationTests::Table table{uintptr_t(&native)}; table.Bind(g_gameModuleBase+0x26db030);
    auto frame=std::make_shared<CpuPresentationSnapshot>(); frame->epoch=g_cpuPresentationEpoch.load(); frame->generation=200;
    frame->vehicleRoots[a].actorId=100; frame->transforms.push_back(transform); frame->byTransform.emplace(transform.transform,0); frame->transformTable=uintptr_t(&table);
    CaptureCpuNosEmitters(*frame); assert(frame->particleEmitters.size()==1);
    auto& sample=frame->particleEmitters.at(e); assert(sample.nitro==n && sample.parent==b && sample.particleActor==p && sample.type==0x370);
    assert(std::fabs(sample.delta[0]+1)<1e-5 && std::fabs(sample.delta[1]-2)<1e-5);
    g_pendingCpuSnapshot=frame; g_callbackData=uintptr_t(data); WriteI64(g_callbackData+DataFrameGenerationOffset,200);
    g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    ParticleEmitterTestSupport::realEmitter=e; g_cpuParticleEmitterOriginal=ParticleEmitterTestSupport::Advance;
    // Reproduce native late attachment publication: the source point advances
    // after capture, while its identity and native body resource stay current.
    const float latePoint=1002.25f; memcpy(emitter+0x50,&latePoint,4);
    const float lateParent=1000.25f; memcpy(body+0x250,&lateParent,4);
    // Two body resources can share the same attachment correction at capture
    // while carrying different native/presented submesh origins. Rechecking
    // both against one live parent incorrectly rejects this valid attachment.
    auto sibling=transform; sibling.transform+=1;
    sibling.native.matrix[12]+=.002f;
    sibling.presented.matrix[13]+=.002f;
    frame->transforms.push_back(sibling);
    auto captureCandidate=sample; assert(CpuNosBodyDelta(*frame,captureCandidate));
    const auto source=std::vector<uint8_t>(emitter,emitter+sizeof(emitter));
    CpuParticleEmitterHook(e,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
    float x=0,y=0; memcpy(&x,state+0x30,4); memcpy(&y,state+0x34,4); assert(x==1001 && y==2 && !memcmp(emitter,source.data(),source.size()));
    float selectedDelta[3]; auto missing=sample; missing.transformHandle+=99;
    assert(!SelectCpuNosEmitterDelta(*frame,missing,emitter,selectedDelta));
    frame->transforms.pop_back();
    renderFlags[1]=1;
    CpuParticleEmitterHook(e,1.f/240); assert(!ParticleEmitterTestSupport::privateInput);
    assert(!memcmp(emitter,source.data(),source.size()));
    // Replay the native job's buffer-1 CALL with its exact return address.
    // The visible local-space flame must consume a private full matrix, not
    // the unchanged emitter matrix that the previous simulation-only fix left.
    const uintptr_t caller=GameBuild::At(g_gameModuleBase,0x170d167),entry=caller-16;
    std::vector<uint8_t> callBytes{0x48,0x83,0xec,0x28,0x48,0xb8};
    const uintptr_t inputHook=reinterpret_cast<uintptr_t>(&CpuNosRenderInputHook);
    for (unsigned i=0;i<8;++i) callBytes.push_back(uint8_t(inputHook>>(i*8)));
    callBytes.insert(callBytes.end(),{0xff,0xd0,0x48,0x83,0xc4,0x28,0xc3});
    memcpy(reinterpret_cast<void*>(entry),callBytes.data(),callBytes.size());
    DWORD oldProtect=0; assert(VirtualProtect(reinterpret_cast<void*>(entry),callBytes.size(),PAGE_EXECUTE_READ,&oldProtect));
    assert(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(entry),callBytes.size()));
    const uintptr_t cameraEntry=GameBuild::At(g_gameModuleBase,0x170d148)-16;
    const uintptr_t cameraHook=reinterpret_cast<uintptr_t>(&CpuNosRenderCameraHook);
    for (unsigned i=0;i<8;++i) callBytes[6+i]=uint8_t(cameraHook>>(i*8));
    assert(VirtualProtect(reinterpret_cast<void*>(cameraEntry),callBytes.size(),PAGE_READWRITE,&oldProtect));
    memcpy(reinterpret_cast<void*>(cameraEntry),callBytes.data(),callBytes.size());
    assert(VirtualProtect(reinterpret_cast<void*>(cameraEntry),callBytes.size(),PAGE_EXECUTE_READ,&oldProtect));
    assert(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(cameraEntry),callBytes.size()));
    cameraCaller=reinterpret_cast<CpuParticleInputFn>(cameraEntry);
    alignas(16) uint8_t constants[0x160]; memset(constants,0x3a,sizeof(constants));
    const float cameraPosition[3]{1005,4,2};
    memcpy(constants+0x80,cameraPosition,12); memcpy(constants+0xa0,cameraPosition,12);
    frame->camera.owner=1; frame->cameraTable=uintptr_t(&table); WritePtr(g_gameModuleBase+NativeCameraResourceRootRva+0x18,uintptr_t(&table));
    memcpy(frame->nativeCamera.high,cameraPosition,12); frame->nativeCamera.rotation[3]=1;
    frame->presentedCamera=frame->nativeCamera; frame->presentedCamera.low[0]=-.5f; frame->presentedCamera.low[1]=.25f; frame->cameraBlended=true;
    cameraNative=uintptr_t(constants); renderConfig=uintptr_t(renderFlags);
    renderCaller=reinterpret_cast<CpuParticleInputFn>(entry); renderNative=e+0x20;
    g_cpuNosRenderJobOriginal=RenderInputConsumer; g_cpuNosRenderInputOriginal=NativeRenderInput; g_cpuNosRenderInput=nullptr;
    g_cpuNosRenderCameraOriginal=NativeRenderCamera;
    assert(CpuSelectNosRenderInput(1,1,renderNative,caller)==renderNative);
    CpuNosRenderJobHook(1);
    assert(renderPrivate && !g_cpuNosRenderInput && renderedWorld[12]==1001 && renderedWorld[13]==2);
    float selectedCamera[3]; memcpy(selectedCamera,renderedCamera+0xa0,12);
    assert(cameraPrivate && selectedCamera[0]==1004.5f && selectedCamera[1]==4.25f && selectedCamera[2]==2);
    uint8_t expectedCamera[0x160]; memcpy(expectedCamera,constants,sizeof(constants));
    memcpy(expectedCamera+0x80,selectedCamera,12); memcpy(expectedCamera+0xa0,selectedCamera,12);
    assert(!memcmp(expectedCamera,renderedCamera,sizeof(expectedCamera)));
    assert(std::fabs(renderedWorld[0])<1e-5 && renderedWorld[1]==1 && renderedWorld[4]==-1 && std::fabs(renderedWorld[5])<1e-5);
    assert(!memcmp(emitter,source.data(),source.size()));
    CheckNosTail(e);
    renderFlags[1]=0; CpuNosRenderJobHook(2); assert(!renderPrivate && cameraPrivate);
    assert(!memcmp(renderedWorld,emitter+0x20,sizeof(renderedWorld)));
    assert(!memcmp(expectedCamera,renderedCamera,sizeof(expectedCamera)));
    assert(!memcmp(emitter,source.data(),source.size()));
    renderFlags[1]=2; CpuNosRenderJobHook(2); assert(!renderPrivate && !cameraPrivate); renderFlags[1]=1;
    constants[0xa0+3]=0x46; CpuNosRenderJobHook(2); assert(!cameraPrivate); memcpy(constants+0xa0,cameraPosition,12);
    frame->cameraBlended=false; CpuNosRenderJobHook(2); assert(!cameraPrivate); frame->cameraBlended=true;
    U32(e+0x1c,2); CpuNosRenderJobHook(2); assert(renderPrivate); U32(e+0x1c,1);
    CpuNosRenderInput sentinel{}; g_cpuNosRenderInput=&sentinel;
    raiseRender=true; renderCaught=false; RenderWithSeh(3);
    assert(renderCaught && g_cpuNosRenderInput==&sentinel); raiseRender=false; g_cpuNosRenderInput=nullptr;
    frame->generation=199; CpuNosRenderJobHook(2); assert(!renderPrivate && !cameraPrivate); frame->generation=200;
    renderFlags[1]=0;
    // Preserve delivered displacement across renders without a physics step.
    frame->generation=201; WriteI64(g_callbackData+DataFrameGenerationOffset,201);
    WriteWorldSplitTranslation(presentedWorld,0,1001.5,0); WriteWorldSplitTranslation(presentedWorld,1,-1,0);
    frame->transforms[0].presented=WorldMatrixToNativeTransform(native,presentedWorld);
    memcpy(emitter+0xe0,&latePoint,4);
    CpuParticleEmitterHook(e,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
    memcpy(&x,state+0x100,4); memcpy(&y,state+0x104,4); assert(x==.5f && y==-1);
    WritePtr(uintptr_t(nitroBinding)+0xa8,a); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); WritePtr(uintptr_t(nitroBinding)+0xa8,b);
    WritePtr(uintptr_t(reference),401); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); WritePtr(uintptr_t(reference),400);
    U32(n+0x378,0); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); U32(n+0x378,1);
    WritePtr(n+8,301); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); WritePtr(n+8,300);
    WritePtr(b+8,201); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); WritePtr(b+8,200);
    WritePtr(e,0); CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); WritePtr(e,g_gameModuleBase+CpuParticleEmitterVtableRva);
    native.low[0]=1; CpuParticleEmitterHook(e,.01f); assert(!ParticleEmitterTestSupport::privateInput); native.low[0]=0;
    // Conflicting body variants, singular matrices and distant unrelated
    // anchors cannot select a correction or borrow another model's pose.
    CpuParticleEmitterSample candidate=sample; auto other=transform; other.presented.matrix[12]+=1; frame->transforms.push_back(other);
    assert(!CpuNosBodyDelta(*frame,candidate)); frame->transforms.pop_back();
    float delta[3],singular[16]{}; assert(!CpuNosPointDelta(singular,presentedWorld,emitterWorld+12,delta));
    float distant[3]{2000,0,0}; assert(!CpuNosPointDelta(parentWorld,presentedWorld,distant,delta));
    CheckDamagedMount(*frame,e,uintptr_t(nitroBinding));
    frame->particleEmitters.clear(); U32(uintptr_t(bodyBinding)+0xc0,0); CaptureCpuNosEmitters(*frame); assert(frame->particleEmitters.empty());
    g_pendingCpuSnapshot.reset(); g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    g_gameModuleBase=oldBase; g_callbackData=oldData; g_cpuParticleEmitterOriginal=original;
    g_cpuNosRenderJobOriginal=renderOriginal; g_cpuNosRenderInputOriginal=inputOriginal; g_cpuNosRenderInput=oldRenderInput;
    g_cpuNosRenderCameraOriginal=cameraOriginal;
    g_cpuInterpolationHooksInstalled.store(installed); g_presentationActive.store(active); g_highFpsPresentationEnabled.store(high); g_cpuParticleEmitterInstalled.store(smoke);
    assert(VirtualFree(image,0,MEM_RELEASE));
    puts("PASS: NOS world-space emission, native local simulation, body placement, shared local/world camera origin, native world-space render matrices, exact readers, foreign-view/coordinate-mode fallback and nested job/SEH lifetime");
}
}
