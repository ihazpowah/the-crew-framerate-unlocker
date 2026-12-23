#pragma once
namespace PlayerTagPresentationTests
{
using namespace IntegratedController;
static void CheckFrame(uintptr_t vehicle,NativeTransformResource&)
{
    const auto savedRender=g_renderCpuSnapshot;const bool savedScope=g_inCpuRenderScope;
    auto frame=std::make_shared<CpuPresentationSnapshot>(*g_pendingCpuSnapshot);
    CpuVehicleRootSample root{};root.actorId=42;root.blended=true;
    root.presented[0]=root.presented[5]=root.presented[10]=root.presented[15]=1;
    root.presented[12]=1000;frame->vehicleRoots[vehicle]=root;
    g_inCpuRenderScope=true;g_renderCpuSnapshot=frame;
    alignas(16) uint8_t record[0x80]{},resource[0x60]{};
    PlayerTagNative::Batch presentedBatch{};
    auto* output=reinterpret_cast<uint8_t*>(&presentedBatch);
    const uintptr_t recordAddress=uintptr_t(record),resourceAddress=uintptr_t(resource);
    WritePtr(resourceAddress+0x48,recordAddress);const unsigned count=1;memcpy(resource+0x50,&count,4);
    record[0x10]=1;
    float pose[20]{};pose[0]=2;pose[5]=3;pose[10]=4;pose[15]=1;pose[12]=1006;
    pose[14]=5;pose[16]=.125f;pose[18]=.5f;memcpy(record+0x20,pose,sizeof(pose));
    // Exercise native binding admission as well as selection. A null optional
    // pose is the supported native mode, not a failed pointer read.
    alignas(16) uint8_t movie[0xe0]{},component[0x180]{},label[0x2b0]{},authored[0xb0]{};
    uint8_t savedVehicle[16];memcpy(savedVehicle,reinterpret_cast<void*>(vehicle),16);
    WritePtr(vehicle,g_gameModuleBase+0x20531f0);const uint64_t actorId=42;memcpy(reinterpret_cast<void*>(vehicle+8),&actorId,8);
    WritePtr(uintptr_t(movie)+0xd0,uintptr_t(component));
    WritePtr(uintptr_t(component),g_gameModuleBase+0x2100df0);
    WritePtr(uintptr_t(component)+0x138,uintptr_t(movie));WritePtr(uintptr_t(component)+0x18,uintptr_t(label));
    WritePtr(uintptr_t(label),g_gameModuleBase+0x20865a0);WritePtr(uintptr_t(label)+0x188,uintptr_t(authored));
    WritePtr(uintptr_t(authored),g_gameModuleBase+0x205db40);
    WritePtr(uintptr_t(authored)+0x18,uintptr_t(label));WritePtr(uintptr_t(authored)+0xa0,uintptr_t(label));
    WritePtr(uintptr_t(authored)+0xa8,vehicle);const unsigned bindingFlags=7;memcpy(authored+0x30,&bindingFlags,4);
    const float offset[4]={0,0,1.25f,1};memcpy(authored+0x90,offset,sizeof(offset));
    const float anchor[8]={1006,0,1.25f,0,0,0,0,0};memcpy(label+0x240,anchor,sizeof(anchor));
    PlayerTagBinding binding;assert(CaptureHolographicsBinding(uintptr_t(movie),binding));
    assert(binding.parent==vehicle && binding.actorId==42 && binding.epoch==frame->epoch);
    WritePtr(uintptr_t(component)+0x178,uintptr_t(label));assert(!CaptureHolographicsBinding(uintptr_t(movie),binding));
    WritePtr(uintptr_t(component)+0x178,0);component[0x94]=1;assert(!CaptureHolographicsBinding(uintptr_t(movie),binding));
    component[0x94]=0;assert(CaptureHolographicsBinding(uintptr_t(movie),binding));
    g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,&binding);
    uint8_t native[0x80];memcpy(native,record,sizeof(native));
    // Four render phases consume one unchanged native Flash batch. The global
    // pending frame may have advanced: the car renderer's latched frame wins.
    const auto savedPending=g_pendingCpuSnapshot;g_pendingCpuSnapshot.reset();
    for(double phase:{0.,.25,.5,.75})
    {
        frame->vehicleRoots[vehicle].presented[12]=float(1000+6*phase);
        assert(SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
        float low=0;memcpy(&low,output+0x60,4);
        assert(std::fabs(1006.+low-(1000+6*phase+.125))<.0001);
        memcpy(&low,output+0x68,4);assert(std::fabs(low-.5)<.0001);
        assert(!memcmp(output,native,0x60) && !memcmp(output+0x6c,native+0x6c,0x14));
        assert(!memcmp(record,native,sizeof(native)));
    }
    // Retired actor identity, epoch and record identity cannot use old entries.
    frame->vehicleRoots[vehicle].actorId++;assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    frame->vehicleRoots[vehicle].actorId--;
    frame->epoch++;assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));frame->epoch--;
    record[0x20]^=1;assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));record[0x20]^=1;
    assert(!SelectPlayerTagBatch(resourceAddress,recordAddress+1,presentedBatch));
    // A shared deduplicated batch with two owners must remain native forever
    // within this worker build, even when the original owner submits again.
    auto other=binding;other.actorId++;
    RememberPlayerTagBatch(resourceAddress,&other);RememberPlayerTagBatch(resourceAddress,&binding);
    assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,nullptr);RememberPlayerTagBatch(resourceAddress,&binding);
    assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    // Authored offsets rotate with the same root basis as the car.
    g_playerTagBatches.clear();binding.offset[0]=2;binding.offset[2]=0;
    auto& selected=frame->vehicleRoots[vehicle].presented;
    selected[0]=selected[5]=0;selected[1]=-1;selected[4]=1;
    RememberPlayerTagBatch(resourceAddress,&binding);assert(SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    float y=0;memcpy(&y,output+0x64,4);assert(std::fabs(y-2)<.0001);
    // Vehicle holograms use the same native Flash batch ABI, but their complete
    // basis follows the parent rotation. A billboard-only translation is wrong
    // for an instrument panel in front of a cockpit camera.
    uint8_t savedRoot[0x60];memcpy(savedRoot,reinterpret_cast<void*>(vehicle+0x240),sizeof(savedRoot));
    uint8_t actorRoot[0x60]{};const float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float nativeX=1006;memcpy(actorRoot,&nativeX,4);memcpy(actorRoot+0x20,identity,sizeof(identity));
    memcpy(reinterpret_cast<void*>(vehicle+0x240),actorRoot,sizeof(actorRoot));
    frame->vehicleRoots[vehicle].presented[12]=1000;
    for(uintptr_t type:{uintptr_t(0x2085a60),uintptr_t(0x20a61e0)})
    {
        WritePtr(uintptr_t(label),g_gameModuleBase+type);
        PlayerTagBinding hologram;assert(CaptureHolographicsBinding(uintptr_t(movie),hologram));
        assert(hologram.hologram && hologram.parent==vehicle && hologram.actorId==42);
        pose[12]=1008;memcpy(record+0x20,pose,sizeof(pose));
        uint8_t unchanged[sizeof(record)];memcpy(unchanged,record,sizeof(record));
        g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,&hologram);
        assert(SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
        assert(std::fabs(double(presentedBatch.pose.matrix[12])+presentedBatch.pose.low[0]-1000)<.0001);
        assert(std::fabs(double(presentedBatch.pose.matrix[13])+presentedBatch.pose.low[1]-2.125)<.0001);
        assert(std::fabs(presentedBatch.pose.matrix[0])<.0001 && std::fabs(presentedBatch.pose.matrix[1]-2)<.0001);
        assert(std::fabs(presentedBatch.pose.matrix[4]+3)<.0001 && std::fabs(presentedBatch.pose.matrix[5])<.0001);
        assert(!memcmp(record,unchanged,sizeof(record)));
        assert(!memcmp(&presentedBatch,unchanged,offsetof(PlayerTagNative::Batch,pose)));
        assert(!memcmp(presentedBatch.spans,unchanged+offsetof(PlayerTagNative::Batch,spans),sizeof(presentedBatch.spans)));
        WritePtr(uintptr_t(authored)+0xa8,uintptr_t(label));
        assert(!CaptureHolographicsBinding(uintptr_t(movie),hologram));
        WritePtr(uintptr_t(authored)+0xa8,vehicle);
    }
    // Live motorcycle owner: HudDashboard -> Mecha -> Body -> Bike. The
    // dashboard and body legitimately omit binding bit 2; requiring flags&7
    // admitted none of the observed dashboard movies. Exercise the actual
    // ancestry and small Flash scale, not just a synthetic direct attachment.
    alignas(16) uint8_t mecha[0x190]{},body[0x190]{},mechaBinding[0xb0]{},bodyBinding[0xb0]{};
    WritePtr(vehicle,g_gameModuleBase+0x2088530);
    WritePtr(uintptr_t(label),g_gameModuleBase+0x2085a60);
    WritePtr(uintptr_t(mecha),g_gameModuleBase+0x20f1dd0);
    WritePtr(uintptr_t(body),g_gameModuleBase+0x20f1ad0);
    const uintptr_t chainActors[]={uintptr_t(label),uintptr_t(mecha),uintptr_t(body)};
    const uintptr_t chainBindings[]={uintptr_t(authored),uintptr_t(mechaBinding),uintptr_t(bodyBinding)};
    const uintptr_t chainParents[]={uintptr_t(mecha),uintptr_t(body),vehicle};
    const unsigned chainFlags[]={0x1c3,0x1e7,0x1e3};
    for(unsigned i=0;i<3;++i)
    {
        WritePtr(chainActors[i]+0x188,chainBindings[i]);
        WritePtr(chainBindings[i],g_gameModuleBase+0x205db40);
        WritePtr(chainBindings[i]+0x18,chainActors[i]);WritePtr(chainBindings[i]+0xa0,chainActors[i]);
        WritePtr(chainBindings[i]+0xa8,chainParents[i]);
        memcpy(reinterpret_cast<void*>(chainBindings[i]+0x30),chainFlags+i,4);
    }
    PlayerTagBinding motorcycle;
    assert(CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    assert(motorcycle.hologram && motorcycle.parent==vehicle && motorcycle.actorId==42);
    const float panelScale=.0403694f;
    memset(pose,0,sizeof(pose));pose[0]=pose[5]=pose[10]=panelScale;pose[15]=1;
    pose[12]=1008;pose[16]=.125f;pose[18]=.5f;memcpy(record+0x20,pose,sizeof(pose));
    uint8_t nativePanel[sizeof(record)];memcpy(nativePanel,record,sizeof(record));
    g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,&motorcycle);
    for(double phase:{0.,.25,.5,.75})
    {
        selected[12]=float(1000+6*phase);
        assert(SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
        assert(std::fabs(double(presentedBatch.pose.matrix[12])+presentedBatch.pose.low[0]-(1000+6*phase))<.0001);
        assert(std::fabs(double(presentedBatch.pose.matrix[13])+presentedBatch.pose.low[1]-2.125)<.0001);
        assert(std::fabs(presentedBatch.pose.matrix[1]-panelScale)<.000001);
        assert(std::fabs(presentedBatch.pose.matrix[4]+panelScale)<.000001);
        assert(!memcmp(record,nativePanel,sizeof(record)));
        assert(!memcmp(&presentedBatch,nativePanel,offsetof(PlayerTagNative::Batch,pose)));
        assert(!memcmp(presentedBatch.spans,nativePanel+offsetof(PlayerTagNative::Batch,spans),sizeof(presentedBatch.spans)));
    }
    for(unsigned i=0;i<3;++i)
    {
        // Every ancestry link must remain resolved and reciprocal. The
        // optional bit cannot substitute for either required attachment bit.
        for(unsigned flags:{chainFlags[i]&~1u,chainFlags[i]&~2u})
        {
            memcpy(reinterpret_cast<void*>(chainBindings[i]+0x30),&flags,4);
            assert(!CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
        }
        memcpy(reinterpret_cast<void*>(chainBindings[i]+0x30),chainFlags+i,4);
        WritePtr(chainBindings[i]+0xa0,vehicle);
        assert(!CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
        WritePtr(chainBindings[i]+0xa0,chainActors[i]);
    }
    WritePtr(uintptr_t(bodyBinding)+0xa8,uintptr_t(mecha));
    assert(!CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    WritePtr(uintptr_t(bodyBinding)+0xa8,vehicle);
    WritePtr(uintptr_t(component)+0x138,0);
    assert(!CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    WritePtr(uintptr_t(component)+0x138,uintptr_t(movie));
    assert(CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    // Reusing capture output across delivery modes must clear the old mode and
    // pose. Unsupported actors leave the last successful capture untouched.
    WritePtr(uintptr_t(label),g_gameModuleBase+0x20865a0);
    WritePtr(uintptr_t(authored)+0xa8,vehicle);memcpy(authored+0x30,&bindingFlags,4);
    assert(CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    assert(!motorcycle.hologram && motorcycle.offset[2]==1.25f);
    for (float value:motorcycle.nativeParent) assert(value==0);
    WritePtr(uintptr_t(label),g_gameModuleBase+0x2085a60);
    WritePtr(uintptr_t(authored)+0xa8,uintptr_t(mecha));memcpy(authored+0x30,chainFlags,4);
    assert(CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    for (float value:motorcycle.offset) assert(value==0);
    for (double value:motorcycle.nativeAnchor) assert(value==0);
    WritePtr(uintptr_t(label),g_gameModuleBase+0x20531f0);
    assert(!CaptureHolographicsBinding(uintptr_t(movie),motorcycle));
    assert(motorcycle.hologram && motorcycle.parent==vehicle && motorcycle.actorId==42);
    WritePtr(uintptr_t(label),g_gameModuleBase+0x2085a60);

    // Finite, nonsingular native input can overflow during rotation. Reject the
    // corrected pose before committing any private output fields.
    float savedSelected[16];memcpy(savedSelected,selected,sizeof(savedSelected));
    selected[0]=selected[5]=std::sqrt(.5f);selected[1]=-selected[0];selected[4]=selected[0];
    const float large=std::numeric_limits<float>::max()*.9f;
    pose[0]=pose[4]=pose[5]=pose[10]=large;pose[1]=-large;
    memcpy(record+0x20,pose,sizeof(pose));
    NativeTransformResource largeNative{};
    memcpy(largeNative.matrix,pose,sizeof(largeNative.matrix));memcpy(largeNative.low,pose+16,sizeof(largeNative.low));
    float largeWorld[16];assert(NativeTransformToWorldMatrix(largeNative,largeWorld));
    memcpy(nativePanel,record,sizeof(record));
    g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,&motorcycle);
    assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    assert(!memcmp(&presentedBatch,nativePanel,sizeof(record)) && !memcmp(record,nativePanel,sizeof(record)));
    // Degenerate and nonfinite native panel bases also retain native input.
    for (float invalid:{0.f,std::numeric_limits<float>::quiet_NaN()})
    {
        memset(pose,0,sizeof(pose));pose[0]=invalid;pose[5]=pose[10]=panelScale;pose[15]=1;
        memcpy(record+0x20,pose,sizeof(pose));memcpy(nativePanel,record,sizeof(record));
        g_playerTagBatches.clear();RememberPlayerTagBatch(resourceAddress,&motorcycle);
        assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
        assert(!memcmp(record,nativePanel,sizeof(record)));
    }
    memcpy(selected,savedSelected,sizeof(savedSelected));
    memcpy(reinterpret_cast<void*>(vehicle+0x240),savedRoot,sizeof(savedRoot));
    g_inCpuRenderScope=false;assert(!SelectPlayerTagBatch(resourceAddress,recordAddress,presentedBatch));
    memcpy(reinterpret_cast<void*>(vehicle),savedVehicle,16);
    g_playerTagBatches.clear();g_pendingCpuSnapshot=savedPending;g_renderCpuSnapshot=savedRender;g_inCpuRenderScope=savedScope;
}
}
