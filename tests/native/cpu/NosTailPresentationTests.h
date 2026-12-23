#pragma once
// Included inside NosFlamePresentationTests with its native ownership fixture.
static uintptr_t tailParticles=0;
static uintptr_t __fastcall TailInput(uintptr_t job,unsigned index)
{ return index==0 ? tailParticles : NativeRenderInput(job,index); }
static uintptr_t __fastcall TailCount(uintptr_t,unsigned) { return 1; }
static CpuTyreVertexFn tailCaller=nullptr;
static float tailQuad[16],tailDelivered[16],tailAttributes[16];
static bool tailPrivate=false;
static void __fastcall TailWriter(uintptr_t output,const float* positions,const float* colors,uintptr_t uv,uintptr_t payload,const float* normals)
{
    assert(output==1 && colors==tailAttributes && uv==2 && payload==tailParticles+0xb0 && normals==tailAttributes);
    tailPrivate=positions!=tailQuad; memcpy(tailDelivered,positions,64);
}
static void __fastcall TailConsumer(uintptr_t job)
{
    const auto* outer=g_cpuNosTailScope; assert(outer && !g_cpuTyreParticleScope);
    if (job==1) { CpuNosRenderJobHook(2); assert(g_cpuNosTailScope==outer); }
    tailCaller(1,tailQuad,tailAttributes,2,tailParticles+0xb0,tailAttributes);
    if (raiseRender) RaiseException(0xe000ad01,0,0,nullptr);
}
static CpuTyreVertexFn TailCaller()
{
    std::vector<uint8_t> code{0x48,0x83,0xec,0x38,0x48,0x8b,0x44,0x24,0x60,0x48,0x89,0x44,0x24,0x20,
        0x48,0x8b,0x44,0x24,0x68,0x48,0x89,0x44,0x24,0x28,0x48,0xb8};
    const uintptr_t hook=uintptr_t(&CpuTyreVertexHook);
    for (unsigned i=0;i<8;++i) code.push_back(uint8_t(hook>>(i*8)));
    code.insert(code.end(),{0xff,0xd0});
    const uintptr_t entry=GameBuild::At(g_gameModuleBase,0x170ea06)-code.size();
    code.insert(code.end(),{0x48,0x83,0xc4,0x38,0xc3}); DWORD protect=0;
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_READWRITE,&protect));
    memcpy(reinterpret_cast<void*>(entry),code.data(),code.size());
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_EXECUTE_READ,&protect));
    assert(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(entry),code.size()));
    return reinterpret_cast<CpuTyreVertexFn>(entry);
}
static void CheckNosTail(uintptr_t emitter)
{
    const auto oldInput=g_cpuNosRenderInputOriginal,oldScalar=g_cpuTyreScalarOriginal;
    const bool installed=g_cpuTyreVertexInstalled.exchange(true);
    const auto oldScope=g_cpuNosTailScope;
    const uintptr_t state=g_pendingCpuSnapshot->particleEmitters.at(emitter).state;
    uint8_t savedEmitter[0x150],savedState[0x180];
    assert(SafeCopyFrom(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyFrom(state,savedState,sizeof(savedState)));
    alignas(16) uint8_t operators[0x90]{},particle[0xc0]{};
    float parameter=1.f,multiplier=1.f,simulation[3]{1001.5f,3.f,0.f};
    WritePtr(emitter+0x68,uintptr_t(operators)); U32(emitter+0x70,1);
    WritePtr(emitter+0x78,uintptr_t(&parameter)); U32(emitter+0x80,4);
    WritePtr(uintptr_t(operators),GameBuild::At(g_gameModuleBase,0x166b810));
    U32(uintptr_t(operators)+0x48,0x80000001u);
    assert(SafeCopyTo(state+0x174,&multiplier,4) && SafeCopyTo(state+0x30,simulation,12));
    U32(uintptr_t(particle),17); const float age=.1f,life=.16f;
    memcpy(particle+4,&age,4); memcpy(particle+8,&life,4);
    WritePtr(state+0xe0,uintptr_t(particle)); U32(state+0xe8,1);
    tailParticles=uintptr_t(particle); g_cpuNosRenderInputOriginal=TailInput; g_cpuTyreScalarOriginal=TailCount;
    *reinterpret_cast<uint8_t*>(renderConfig+1)=0;
    // Stopped emission and inactive birth state must not disable an existing
    // fully attached flare's final placement during the fade-out.
    U32(emitter+0x1c,2); *reinterpret_cast<uint8_t*>(state+0xd0)=0;
    auto* scope=PrepareCpuNosTailScope(2); assert(scope && scope->frame==g_pendingCpuSnapshot);
    assert(scope->delta[0]==-.5f && scope->delta[1]==-1.f);
    g_cpuNosTailScope=scope;
    float quad[16],output[16];
    for (unsigned v=0;v<4;++v) { quad[v*4]=1001.5f+v*.125f; quad[v*4+1]=3.f; quad[v*4+2]=0.f; quad[v*4+3]=1.f; }
    const uintptr_t payload=uintptr_t(particle)+0xb0,caller=GameBuild::At(g_gameModuleBase,0x170ea06);
    assert(PrepareCpuNosTailVertices(payload,quad,output,caller));
    for (unsigned v=0;v<4;++v)
    { assert(output[v*4]==1001.f+v*.125f && output[v*4+1]==2.f && output[v*4+2]==0.f && output[v*4+3]==1.f); }
    assert(quad[0]==1001.5f && quad[1]==3.f);
    assert(!PrepareCpuNosTailVertices(payload,quad,output,caller+1));
    assert(!PrepareCpuNosTailVertices(payload+1,quad,output,caller));
    assert(!PrepareCpuNosTailVertices(payload+0xc0,quad,output,caller));
    U32(uintptr_t(particle),0x80000011u); assert(!PrepareCpuNosTailVertices(payload,quad,output,caller)); U32(uintptr_t(particle),17);
    FinishCpuNosTailScope(scope); g_cpuNosTailScope=nullptr;
    // Execute the exact six-argument native writer call, including nested
    // worker scopes and native structured-exception unwinding.
    const auto oldJob=g_cpuNosRenderJobOriginal; const auto oldWriter=g_cpuTyreVertexOriginal;
    g_cpuNosRenderJobOriginal=TailConsumer; g_cpuTyreVertexOriginal=TailWriter; tailCaller=TailCaller();
    memcpy(tailQuad,quad,sizeof(quad)); CpuNosRenderJobHook(1);
    assert(tailPrivate && tailDelivered[0]==1001.f && tailDelivered[1]==2.f && !g_cpuNosTailScope);
    assert(!memcmp(quad,tailQuad,sizeof(quad)));
    raiseRender=true; renderCaught=false; RenderWithSeh(3); raiseRender=false;
    assert(renderCaught && !g_cpuNosTailScope && !g_cpuNosRenderInput && !g_cpuTyreParticleScope);
    g_cpuNosRenderJobOriginal=oldJob; g_cpuTyreVertexOriginal=oldWriter;
    parameter=0.f; assert(!PrepareCpuNosTailScope(2));
    parameter=.5f; assert(!PrepareCpuNosTailScope(2)); parameter=1.f;
    U32(uintptr_t(operators)+0x48,0x1u); assert(!PrepareCpuNosTailScope(2)); U32(uintptr_t(operators)+0x48,0x80000001u);
    U32(uintptr_t(operators)+0x48,0x80000101u); assert(!PrepareCpuNosTailScope(2)); U32(uintptr_t(operators)+0x48,0x80000001u);
    multiplier=.5f; assert(SafeCopyTo(state+0x174,&multiplier,4)); assert(!PrepareCpuNosTailScope(2));
    multiplier=1.f; assert(SafeCopyTo(state+0x174,&multiplier,4));
    U32(uintptr_t(operators)+0xc,3); assert(!PrepareCpuNosTailScope(2)); U32(uintptr_t(operators)+0xc,0);
    *reinterpret_cast<uint8_t*>(renderConfig+1)=1; assert(!PrepareCpuNosTailScope(2));
    *reinterpret_cast<uint8_t*>(renderConfig+1)=0;
    WritePtr(state+0xe0,uintptr_t(particle)+0xc0); assert(!PrepareCpuNosTailScope(2)); WritePtr(state+0xe0,uintptr_t(particle));
    const LONG64 generation=ReadI64(g_callbackData+DataFrameGenerationOffset);
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation+1); assert(!PrepareCpuNosTailScope(2));
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation);
    WritePtr(emitter+0x60,state+8); assert(!PrepareCpuNosTailScope(2)); WritePtr(emitter+0x60,state);
    assert(PrepareCpuNosTailVertices(payload,quad,output,caller)==false);
    assert(SafeCopyTo(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyTo(state,savedState,sizeof(savedState)));
    *reinterpret_cast<uint8_t*>(renderConfig+1)=1;
    g_cpuNosRenderInputOriginal=oldInput; g_cpuTyreScalarOriginal=oldScalar;
    g_cpuTyreVertexInstalled.store(installed); g_cpuNosTailScope=oldScope;
}
