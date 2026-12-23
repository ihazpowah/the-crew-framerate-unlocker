#pragma once
namespace TyreSmokeRenderTests
{
using namespace IntegratedController;
static uintptr_t emitter=0,config=0,camera=0;
static CpuParticleInputFn cameraCaller=nullptr,matrixCaller=nullptr;
static uint8_t delivered[0x160];
static bool privateCamera=false;
static void WriteCount(uintptr_t address,unsigned value) { assert(SafeCopyTo(address,&value,sizeof(value))); }
static uintptr_t __fastcall NativeInput(uintptr_t,unsigned index)
{ return index==1 ? emitter+0x20 : index==2 ? config : 0; }
static uintptr_t __fastcall NativeCamera(uintptr_t,unsigned) { return camera; }
static void __fastcall Consume(uintptr_t job)
{
    const uintptr_t selected=cameraCaller(job,0);
    privateCamera=selected!=camera;
    memcpy(delivered,reinterpret_cast<void*>(selected),sizeof(delivered));
    // Camera correction must not add an emitter-matrix correction to smoke.
    assert(matrixCaller(job,1)==emitter+0x20);
}
static CpuParticleInputFn Caller(uintptr_t address,uintptr_t hook)
{
    const uintptr_t entry=address-16;
    std::vector<uint8_t> code{0x48,0x83,0xec,0x28,0x48,0xb8};
    for (unsigned i=0;i<8;++i) code.push_back(uint8_t(hook>>(i*8)));
    code.insert(code.end(),{0xff,0xd0,0x48,0x83,0xc4,0x28,0xc3});
    DWORD protection=0;
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_READWRITE,&protection));
    memcpy(reinterpret_cast<void*>(entry),code.data(),code.size());
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_EXECUTE_READ,&protection));
    assert(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(entry),code.size()));
    return reinterpret_cast<CpuParticleInputFn>(entry);
}
static void Check(CpuPresentationSnapshot& frame,uintptr_t smoke)
{
    const auto oldJob=g_cpuNosRenderJobOriginal;
    const auto oldInput=g_cpuNosRenderInputOriginal,oldCamera=g_cpuNosRenderCameraOriginal;
    const auto oldScope=g_cpuNosRenderInput;
    const auto oldBinding=frame.camera;
    const auto oldNative=frame.nativeCamera,oldPresented=frame.presentedCamera;
    const auto oldCameraTable=frame.cameraTable;
    const bool oldBlended=frame.cameraBlended;
    uintptr_t oldConfig=0; assert(SafeRead(smoke+0x130,&oldConfig));
    alignas(16) uint8_t flags[0xa0]{},constants[0x160],expected[0x160];
    memset(constants,0x39,sizeof(constants));
    const float nativePosition[3]{56000,57000,1100},presentedPosition[3]{55999.5f,57000.25f,1100.125f};
    memcpy(constants+0x80,nativePosition,12); memcpy(constants+0xa0,nativePosition,12);
    memcpy(expected,constants,sizeof(expected));
    memcpy(expected+0x80,presentedPosition,12); memcpy(expected+0xa0,presentedPosition,12);
    emitter=smoke; config=uintptr_t(flags); camera=uintptr_t(constants); WritePtr(smoke+0x130,config);
    const auto source=std::vector<uint8_t>(reinterpret_cast<uint8_t*>(smoke),reinterpret_cast<uint8_t*>(smoke)+0x150);
    frame.camera.owner=1; frame.cameraTable=frame.wheelTable; frame.cameraBlended=true;
    frame.nativeCamera={}; memcpy(frame.nativeCamera.high,nativePosition,12); frame.nativeCamera.rotation[3]=1;
    frame.presentedCamera=frame.nativeCamera;
    for (unsigned a=0;a<3;++a) frame.presentedCamera.low[a]=presentedPosition[a]-nativePosition[a];
    WritePtr(GameBuild::At(g_gameModuleBase,NativeCameraResourceRootRva)+0x18,frame.cameraTable);
    cameraCaller=Caller(GameBuild::At(g_gameModuleBase,0x170d148),uintptr_t(&CpuNosRenderCameraHook));
    matrixCaller=Caller(GameBuild::At(g_gameModuleBase,0x170d167),uintptr_t(&CpuNosRenderInputHook));
    g_cpuNosRenderJobOriginal=Consume; g_cpuNosRenderInputOriginal=NativeInput; g_cpuNosRenderCameraOriginal=NativeCamera;
    g_cpuNosRenderInput=nullptr;
    auto run=[&](bool corrected)
    {
        uint8_t nativeInput[0x160]; memcpy(nativeInput,constants,sizeof(nativeInput));
        CpuNosRenderJobHook(1);
        assert(!g_cpuNosRenderInput && privateCamera==corrected);
        assert(!memcmp(delivered,corrected ? expected : constants,sizeof(constants)));
        assert(!memcmp(constants,nativeInput,sizeof(constants)));
    };
    run(false); flags[1]=1; run(false); flags[1]=2; run(false); flags[1]=0;
    // A presented-camera change must not rewrite only the smoke coordinate origin.
    frame.presentedCamera.low[0]=-.75f;
    const float nextPosition=55999.25f;
    memcpy(expected+0x80,&nextPosition,4); memcpy(expected+0xa0,&nextPosition,4); run(false);
    const float foreign=56001;
    memcpy(constants+0xa0,&foreign,4); run(false); memcpy(constants+0xa0,nativePosition,12);
    memcpy(constants+0x80,&foreign,4); run(false); memcpy(constants+0x80,nativePosition,12);
    frame.cameraBlended=false; run(false); frame.cameraBlended=true;
    --frame.generation; run(false); ++frame.generation;
    auto& sample=frame.particleEmitters.at(smoke);
    sample.ambiguous=true; run(false); sample.ambiguous=false;
    uint64_t id=0; assert(SafeRead(sample.particleActor+8,&id));
    WritePtr(sample.particleActor+8,id+1); run(false); WritePtr(sample.particleActor+8,id);
    const auto saved=sample;
    frame.particleEmitters.erase(smoke); run(false); frame.particleEmitters.emplace(smoke,saved);
    // Camera delivery remains eligible without a live wheel pose.
    const auto index=frame.byWheel.at(saved.wheelHandle);
    frame.wheels[index].native.bytes[0x110]^=1; run(false); frame.wheels[index].native.bytes[0x110]^=1;
    config+=4; run(false); config-=4;
    WritePtr(smoke+0x60,saved.state+16); run(false); WritePtr(smoke+0x60,saved.state);
    WritePtr(smoke,0); run(false); WritePtr(smoke,GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva));
    // Native release moves the same particle actor into +13A8, often clearing
    // its asset key. Camera delivery follows the retained ownership across
    // that handoff; missing motion endpoints retain native simulation.
    const uintptr_t manager=saved.effectManager;
    WritePtr(manager+0x1398,0); WriteCount(manager+0x13a0,0);
    WritePtr(manager+0x13a8,saved.queue); WriteCount(manager+0x13b0,1);
    WritePtr(saved.queue+0x10,~0ull); run(false);
    auto wheels=std::move(frame.wheels); frame.particleEmitters.clear();
    CaptureCpuTyreEmitters(frame);
    assert(frame.particleEmitters.size()==1 && !frame.particleEmitters.at(smoke).renderOnly);
    run(false);
    CpuParticleEmitterHook(smoke,1.f/240); assert(!ParticleEmitterTestSupport::privateInput);
    WriteCount(manager+0x13b0,0); run(false); // Removed native reference.
    frame.wheels=std::move(wheels);
    frame.particleEmitters.clear(); frame.particleEmitters.emplace(smoke,saved);
    WritePtr(saved.queue+0x10,saved.asset);
    WritePtr(manager+0x1398,saved.queue); WriteCount(manager+0x13a0,1);
    WritePtr(manager+0x13a8,0); WriteCount(manager+0x13b0,0); run(false);
    // Recorded latest-build origin trace: twelve consecutive render frames
    // beginning at generation 67582. Native origins stall between physics
    // ticks while the CPU presented camera advances. Keep native constants at
    // both readers until the complete draw-side coordinate conversion is verified.
    struct CapturedCamera { LONG64 tick; double target,end,step; float native[12],presented[12],origin[3],culling[3]; };
    const CapturedCamera captured[]={
        {18647,310.7688617762178,310.78334954194725,0.01666666753590107,{45761.72265625f,54505.3984375f,1728.2071533203125f,0.0f,-0.0013439655303955078f,8.171796798706055e-05f,1.4781951904296875e-05f,0.0f,-0.1032911092042923f,0.11969726532697678f,-0.7286120057106018f,0.666429340839386f},{45761.72265625f,54505.3984375f,1728.2071533203125f,0.0f,-0.17024724185466766f,0.021106470376253128f,0.04988524690270424f,0.0f,-0.10283474624156952f,0.11933951824903488f,-0.7290506362915039f,0.6660842299461365f},{45761.72265625f,54505.3984375f,1728.2071533203125f},{45761.72265625f,54505.3984375f,1728.2071533203125f}},
        {18647,310.77338037639856,310.78334954194725,0.01666666753590107,{45761.72265625f,54505.3984375f,1728.2069091796875f,0.0f,-0.0010726451873779297f,5.930662155151367e-05f,3.600120544433594e-05f,0.0f,-0.10328349471092224f,0.11968894302845001f,-0.7286133766174316f,0.6664305329322815f},{45761.72265625f,54505.3984375f,1728.2069091796875f,0.0f,-0.11745884269475937f,0.01454003807157278f,0.03448566794395447f,0.0f,-0.10297401994466782f,0.1194477453827858f,-0.7289143800735474f,0.6661924123764038f},{45761.72265625f,54505.3984375f,1728.2069091796875f},{45761.72265625f,54505.3984375f,1728.2069091796875f}},
        {18647,310.77796457661316,310.78334954194725,0.01666666753590107,{45761.72265625f,54505.3984375f,1728.206787109375f,0.0f,-0.0009100437164306641f,4.583597183227539e-05f,2.4080276489257812e-05f,0.0f,-0.10327890515327454f,0.11968392878770828f,-0.7286142110824585f,0.666431188583374f},{45761.72265625f,54505.3984375f,1728.206787109375f,0.0f,-0.06382999569177628f,0.00787213072180748f,0.018675778061151505f,0.0f,-0.10311323404312134f,0.1195552721619606f,-0.7287765741348267f,0.6663024425506592f},{45761.72265625f,54505.3984375f,1728.206787109375f},{45761.72265625f,54505.3984375f,1728.206787109375f}},
        {18647,310.78248697659,310.78334954194725,0.01666666753590107,{45761.72265625f,54505.3984375f,1728.206787109375f,0.0f,-0.0008127689361572266f,3.784894943237305e-05f,-5.626678466796875e-05f,0.0f,-0.10327614843845367f,0.11968092620372772f,-0.7286146283149719f,0.6664316058158875f},{45761.72265625f,54505.3984375f,1728.206787109375f,0.0f,-0.010896340012550354f,0.0012918805005028844f,0.0029355259612202644f,0.0f,-0.10324975103139877f,0.11966048181056976f,-0.7286406755447388f,0.6664109826087952f},{45761.72265625f,54505.3984375f,1728.206787109375f},{45761.72265625f,54505.3984375f,1728.206787109375f}},
        {18648,310.7870409768075,310.80001620948315,0.01666666753590107,{45761.91796875f,54505.375f,1728.1484375f,0.0f,9.59634780883789e-05f,-0.0016499757766723633f,5.435943603515625e-05f,0.0f,-0.10376272350549698f,0.12010226398706436f,-0.7280688285827637f,0.6668766736984253f},{45761.91796875f,54505.375f,1728.1484375f,0.0f,-0.15266500413417816f,0.017910439521074295f,0.04539421945810318f,0.0f,-0.10338395088911057f,0.11977426707744598f,-0.7284938097000122f,0.6665303111076355f},{45761.91796875f,54505.375f,1728.1484375f},{45761.91796875f,54505.375f,1728.1484375f}},
        {18648,310.7916484773159,310.80001620948315,0.01666666753590107,{45761.91796875f,54505.375f,1728.1483154296875f,0.0f,0.0003343820571899414f,-0.0016694068908691406f,-1.9550323486328125e-05f,0.0f,-0.10375605523586273f,0.12009499967098236f,-0.7280700206756592f,0.6668777465820312f},{45761.91796875f,54505.375f,1728.1483154296875f,0.0f,-0.09830091893672943f,0.010954867117106915f,0.029318535700440407f,0.0f,-0.1035151258111f,0.1198870986700058f,-0.7283434867858887f,0.6666538715362549f},{45761.91796875f,54505.375f,1728.1483154296875f},{45761.91796875f,54505.375f,1728.1483154296875f}},
        {18648,310.79615007713437,310.80001620948315,0.01666666753590107,{45761.91796875f,54505.375f,1728.148193359375f,0.0f,0.00047647953033447266f,-0.0016809701919555664f,-1.52587890625e-05f,0.0f,-0.1037520095705986f,0.12009056657552719f,-0.7280707359313965f,0.666878342628479f},{45761.91796875f,54505.375f,1728.148193359375f,0.0f,-0.045128822326660156f,0.004154488909989595f,0.01356709934771061f,0.0f,-0.10364162921905518f,0.11999554932117462f,-0.728196918964386f,0.6667748093605042f},{45761.91796875f,54505.375f,1728.148193359375f},{45761.91796875f,54505.375f,1728.148193359375f}},
        {18649,310.800679076463,310.81668287701905,0.01666666753590107,{45762.1171875f,54505.3515625f,1728.0867919921875f,0.0f,-0.000531315803527832f,0.001356959342956543f,-3.421306610107422e-05f,0.0f,-0.10408909618854523f,0.12038174271583557f,-0.727847695350647f,0.667016863822937f},{45762.1171875f,54505.3515625f,1728.0867919921875f,0.0f,-0.19085901975631714f,0.020945196971297264f,0.05894329771399498f,0.0f,-0.10376539826393127f,0.12010215222835541f,-0.728061854839325f,0.6668838858604431f},{45762.1171875f,54505.3515625f,1728.0867919921875f},{45762.1171875f,54505.3515625f,1728.0867919921875f}},
        {18649,310.8052196763456,310.81668287701905,0.01666666753590107,{45762.1171875f,54505.3515625f,1728.086669921875f,0.0f,-0.00037539005279541016f,0.0013442635536193848f,-4.124641418457031e-05f,0.0f,-0.10408467054367065f,0.12037692219018936f,-0.7278484106063843f,0.6670175790786743f},{45762.1171875f,54505.3515625f,1728.086669921875f,0.0f,-0.1368105411529541f,0.015383657068014145f,0.04229195788502693f,0.0f,-0.10385587066411972f,0.12017998844385147f,-0.7280013561248779f,0.6669217944145203f},{45762.1171875f,54505.3515625f,1728.086669921875f},{45762.1171875f,54505.3515625f,1728.086669921875f}},
        {18649,310.8097802763805,310.81668287701905,0.01666666753590107,{45762.1171875f,54505.3515625f,1728.0865478515625f,0.0f,-0.00028192996978759766f,0.0013366937637329102f,3.4570693969726562e-06f,0.0f,-0.10408204048871994f,0.12037403136491776f,-0.7278488874435425f,0.667017936706543f},{45762.1171875f,54505.3515625f,1728.0865478515625f,0.0f,-0.08247547596693039f,0.009793691337108612f,0.025526564568281174f,0.0f,-0.10394537448883057f,0.12025664001703262f,-0.7279407978057861f,0.6669601202011108f},{45762.1171875f,54505.3515625f,1728.0865478515625f},{45762.1171875f,54505.3515625f,1728.0865478515625f}},
        {18649,310.8142790761776,310.81668287701905,0.01666666753590107,{45762.1171875f,54505.3515625f,1728.0865478515625f,0.0f,-0.00022614002227783203f,0.0013321638107299805f,-4.267692565917969e-05f,0.0f,-0.1040804460644722f,0.12037231028079987f,-0.7278491258621216f,0.6670181751251221f},{45762.1171875f,54505.3515625f,1728.0865478515625f,0.0f,-0.028857732191681862f,0.004277930129319429f,0.008852288126945496f,0.0f,-0.10403308272361755f,0.12033168226480484f,-0.727881133556366f,0.666998028755188f},{45762.1171875f,54505.3515625f,1728.0865478515625f},{45762.1171875f,54505.3515625f,1728.0865478515625f}},
        {18650,310.81890267599374,310.83334954455495,0.01666666753590107,{45762.3203125f,54505.33203125f,1728.0260009765625f,0.0f,-0.0018477439880371094f,0.0004665255546569824f,-1.049041748046875e-05f,0.0f,-0.10453051328659058f,0.12078923732042313f,-0.7276256084442139f,0.6671164035797119f},{45762.3203125f,54505.33203125f,1728.0260009765625f,0.0f,-0.17651331424713135f,0.01814679428935051f,0.052444372326135635f,0.0f,-0.10414039343595505f,0.12042784690856934f,-0.7278194427490234f,0.6670313477516174f},{45762.3203125f,54505.33203125f,1728.0260009765625f},{45762.3203125f,54505.33203125f,1728.0260009765625f}},
    };
    const auto savedClock=frame.clock; const auto savedGeneration=frame.generation;
    unsigned heldOrigins=0; bool first=true; float previousOrigin[3]{},previousPresented[3]{};
    for (const auto& row:captured)
    {
        ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
        frame.clock={frame.generation,row.tick-1,row.tick,row.target,row.end,row.step};
        memcpy(&frame.nativeCamera,row.native,sizeof(frame.nativeCamera));
        memcpy(&frame.presentedCamera,row.presented,sizeof(frame.presentedCamera));
        memcpy(constants+0x80,row.culling,12); memcpy(constants+0xa0,row.origin,12);
        memcpy(expected,constants,sizeof(expected));
        float position[3];
        for (unsigned a=0;a<3;++a)
        {
            position[a]=float(double(frame.presentedCamera.high[a])+frame.presentedCamera.low[a]);
            memcpy(expected+0x80+a*4,position+a,4); memcpy(expected+0xa0+a*4,position+a,4);
        }
        run(false);
        if (!first && !memcmp(row.origin,previousOrigin,12) && memcmp(position,previousPresented,12)) ++heldOrigins;
        memcpy(previousOrigin,row.origin,12); memcpy(previousPresented,position,12); first=false;
    }
    assert(heldOrigins>0);
    frame.generation=savedGeneration; frame.clock=savedClock;
    WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    assert(!memcmp(reinterpret_cast<void*>(smoke),source.data(),source.size()));
    WritePtr(smoke+0x130,oldConfig);
    frame.camera=oldBinding; frame.cameraTable=oldCameraTable; frame.cameraBlended=oldBlended;
    frame.nativeCamera=oldNative; frame.presentedCamera=oldPresented;
    WritePtr(GameBuild::At(g_gameModuleBase,NativeCameraResourceRootRva)+0x18,oldCameraTable);
    g_cpuNosRenderJobOriginal=oldJob; g_cpuNosRenderInputOriginal=oldInput;
    g_cpuNosRenderCameraOriginal=oldCamera; g_cpuNosRenderInput=oldScope;
    puts("PASS: tyre smoke native camera/origin across recorded camera drift, both coordinate modes, unchanged matrices/constants, zero-step renders and active/released ownership");
}
}
