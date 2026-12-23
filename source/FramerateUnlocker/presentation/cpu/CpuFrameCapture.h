#pragma once

// Included inside IntegratedController by CpuInterpolation.h, in dependency order.
// Shared production pass; kept separate so synthetic benchmarks exercise the actual
// model, wheel and palette presentation work without native game fixtures.
static void CpuPresentModels(CpuPresentationSnapshot& frame,LONG64 tick,double end,double target,ULONGLONG now=GetTickCount64())
{
    if (tick<g_cpuHistoryTick || now<g_cpuHistoryMilliseconds)
    { g_cpuVehicleRootHistory.clear(); g_cpuTransformHistory.clear(); g_cpuWheelHistory.clear(); g_cpuPaletteHistory.clear(); }
    g_cpuHistoryTick=tick; g_cpuHistoryMilliseconds=now; ++g_cpuHistoryCaptureId;
    PresentCpuVehicleRoots(frame,tick,end,target,now);

    frame.byTransform.reserve(frame.transforms.size());
    for (auto& sample:frame.transforms)
    {
        auto& entry=CpuHistoryFor(g_cpuTransformHistory,sample.transform); auto& history=entry.value;
        sample.presented=sample.native; sample.blended=false;
        // Still and unchanged within the tick it was last presented in (most of a parked or
        // static scene between physics ticks): the full path would observe the same pose
        // (no history change), blend equal endpoints to the current matrix, which converts
        // back to these native bytes, and report whether target lies within the endpoints.
        if (entry.staticPose && history.tick>=0 && history.tick==tick && history.poseIdentity==sample.poseIdentity &&
            !(end<history.timeSeconds) && CpuSameNativePose(entry.staticNative,sample.native))
        {
            UCENSUS_ADD(StaticFast); sample.blended=CpuEndpointsCover(history,target) && !(tick<=entry.nativeMotionTick+1);
            if (entry.staticFrames<UINT8_MAX) ++entry.staticFrames;
            MarkCpuHistoryObserved(entry,sample.owner,tick,now);
            frame.byTransform.emplace(sample.transform,size_t(&sample-frame.transforms.data()));
            continue;
        }
        // A new tick over still bytes takes this path too; the count continues only for the same bytes.
        const unsigned staticFrames=entry.staticPose && CpuSameNativePose(entry.staticNative,sample.native) ? entry.staticFrames : 0;
        entry.staticPose=false; entry.staticFrames=0; UCENSUS_ADD(FullPath);
        float world[16], presented[16];
        if (!NativeTransformToWorldMatrix(sample.native,world,&history)) { history={}; continue; }
        // A root moved by animation already advances between physics ticks.
        if (sample.characterRoot && history.tick==tick && MatrixPositionDistanceSquared(world,history.current)!=0) entry.nativeMotionTick=tick;
        sample.blended=CpuInterpolate(history,sample.poseIdentity,world,tick,end,target,presented,AffineBasis);
        if (tick<=entry.nativeMotionTick+1) sample.blended=false;
        history.basisAdmitted=true;
        MarkCpuHistoryObserved(entry,sample.owner,tick,now);
        if (history.previousTick>=0 && history.poseIdentity==sample.poseIdentity && history.tick==tick && !memcmp(history.previous,history.current,sizeof(history.current)))
        { entry.staticPose=true; entry.staticNative=sample.native; entry.staticFrames=uint8_t(std::min(staticFrames+1,unsigned(UINT8_MAX))); }
        sample.presented=WorldMatrixToNativeTransform(sample.native,presented);
        frame.byTransform.emplace(sample.transform,size_t(&sample-frame.transforms.data()));
    }

    frame.byWheel.reserve(frame.wheels.size());
    for (auto& sample:frame.wheels)
    {
        auto& entry=CpuHistoryFor(g_cpuWheelHistory,sample.handle); auto& history=entry.value;
        const auto pose=CpuWheelPose(sample.native);
        float world[16],presented[16]; sample.presented=sample.native; sample.blended=false;
        if (NativeTransformToWorldMatrix(pose,world,&history))
        {
            sample.blended=CpuInterpolate(history,sample.poseIdentity,world,tick,end,target,presented,AffineBasis);
            history.basisAdmitted=true;
            MarkCpuHistoryObserved(entry,sample.owner,tick,now);
            sample.presented=CpuWheelFromWorld(sample.native,presented);
        }
        else history={};
        frame.byWheel.emplace(sample.handle,size_t(&sample-frame.wheels.data()));
    }

    for (auto& sample:frame.palettes)
    {
        auto& entry=CpuHistoryFor(g_cpuPaletteHistory,sample.handle); auto& history=entry.value;
        if (history.poseIdentity!=sample.poseIdentity || history.bones.size()!=sample.native.size()) history={};
        history.poseIdentity=sample.poseIdentity; history.bones.resize(sample.native.size());
        bool valid=false;
        for (size_t i=0;i<sample.native.size();++i)
        {
            float world[16], presented[16];
            if (!CpuBoneWorld(sample.native[i],world,&history.bones[i]))
            { history.bones[i]={}; sample.presented[i]=sample.native[i]; continue; }
            CpuInterpolate(history.bones[i],sample.poseIdentity,world,tick,end,target,presented,AffineBasis);
            history.bones[i].basisAdmitted=true;
            valid=true;
            sample.presented[i]=CpuBoneFromWorld(sample.native[i],presented);
        }
        if (valid) MarkCpuHistoryObserved(entry,sample.owner,tick,now);
    }

    {  CpuPruneHistories(tick,now); }

}

#ifdef THECREW_UNLOCKER_CENSUS
// Census build: one capture's clock and, when the native bytes changed, its samples (UnlockerCensus.h).
static void CensusRecordCapture(const CpuPresentationSnapshot& frame,LONG64 previous,LONG64 tick,double alpha,double step,double target,double start,double end)
{
    using namespace UnlockerCensus; auto& r=recorder;
    if (frame.transforms.size()<50) return; // gameplay only
    // Recording starts RecordDelaySeconds() after the first gameplay capture (loading is past by then).
    static LONGLONG gameplay=0; if (!gameplay) gameplay=Now(); if (Microseconds(Now()-gameplay)<RecordDelaySeconds()*1e6) return;
    if (!r.file)
    {   if (r.files>=kRecordFiles) return;
        SYSTEMTIME t{}; GetLocalTime(&t); wchar_t name[64]; swprintf_s(name,L"\\unlocker-record-%02u%02u%02u.bin",t.wHour,t.wMinute,t.wSecond);
        const std::wstring path=Folder()+name;
        if (_wfopen_s(&r.file,path.c_str(),L"wb") || !r.file) { r.file=nullptr; r.files=kRecordFiles; return; }
        ++r.files; r.started=Now(); r.lastHash=0; std::fwrite("TCUR",1,4,r.file); const std::uint32_t version=1; std::fwrite(&version,4,1,r.file);
        pageSet.dumpDue=true; }
    std::uint64_t h=1469598103934665603ull;
    for (const auto& s:frame.transforms) h=Hash(h,&s.native,sizeof(s.native));
    for (const auto& s:frame.wheels) h=Hash(h,&s.native,sizeof(s.native));
    for (const auto& s:frame.palettes) h=Hash(h,s.native.data(),s.native.size()*sizeof(CpuBoneMatrix));
    const bool samples=h!=r.lastHash; r.lastHash=h; r.buffer.clear();
    r.Put(std::uint32_t(0x54504143u)); r.Put(std::int64_t(frame.generation)); r.Put(std::int64_t(previous)); r.Put(std::int64_t(tick));
    r.Put(alpha); r.Put(step); r.Put(target); r.Put(start); r.Put(end);
    r.Put(std::uint32_t(frame.transforms.size())); r.Put(std::uint32_t(frame.wheels.size())); r.Put(std::uint32_t(frame.palettes.size())); r.Put(std::uint32_t(samples?1:0));
    if (samples)
    {   for (const auto& s:frame.transforms) { r.Put(std::uint64_t(s.transform)); r.Put(std::uint64_t(s.poseIdentity)); r.Put(std::uint64_t(s.owner.actor)); r.Put(std::uint8_t(s.characterRoot)); r.Put(s.native); }
        for (const auto& s:frame.wheels) { r.Put(std::uint64_t(s.handle)); r.Put(std::uint64_t(s.poseIdentity)); r.Put(std::uint64_t(s.owner.actor)); r.Put(s.native); }
        for (const auto& s:frame.palettes) { r.Put(std::uint64_t(s.handle)); r.Put(std::uint64_t(s.poseIdentity)); r.Put(std::uint64_t(s.owner.actor)); r.Put(std::uint32_t(s.native.size())); r.Put(s.native.data(),s.native.size()*sizeof(CpuBoneMatrix)); } }
    std::fwrite(r.buffer.data(),1,r.buffer.size(),r.file);
    if (Microseconds(Now()-r.started)>kRecordSeconds*1e6) { std::fclose(r.file); r.file=nullptr; }
}
// After the tracked capture: 'PAGE' {u32 count, u64 address and 4,096 bytes each} and 'STAT' (globals
// and lifetime records) blocks, then the recording goes on.
static void CensusDumpPages()
{
    using namespace UnlockerCensus; auto& r=recorder; tracking=false;
    auto& pages=pageSet.pages; std::sort(pages.begin(),pages.end()); pages.erase(std::unique(pages.begin(),pages.end()),pages.end());
    if (!r.file) { pages.clear(); return; }
    r.buffer.clear(); std::vector<char> page(0x1000); std::uint32_t kept=0;
    r.Put(std::uint32_t(0x45474150u)); const size_t countAt=r.buffer.size(); r.Put(std::uint32_t(0));
    for (const auto address:pages) if (SafeCopyFrom(address,page.data(),page.size())) { r.Put(std::uint64_t(address)); r.Put(page.data(),page.size()); ++kept; }
    std::memcpy(r.buffer.data()+countAt,&kept,4);
    r.Put(std::uint32_t(0x54415453u)); r.Put(std::uint64_t(g_gameModuleBase)); r.Put(std::uint64_t(g_callbackData)); r.Put(std::uint64_t(g_subsystem.load()));
    r.Put(std::uint64_t(g_cpuBootstrappedRegistry)); r.Put(g_selectedVehicleBinding); r.Put(g_cpuCamera);
    r.Put(std::uint32_t(g_vehicleLifetimes.size())); for (const auto& [actor,record]:g_vehicleLifetimes) { r.Put(std::uint64_t(actor)); r.Put(record); }
    r.Put(std::uint32_t(g_propLifetimes.size())); for (const auto& [component,record]:g_propLifetimes) { r.Put(std::uint64_t(component)); r.Put(record); }
    r.Put(std::uint32_t(g_characterLifetimes.size())); for (const auto& [actor,record]:g_characterLifetimes) { r.Put(std::uint64_t(actor)); r.Put(record); }
    std::fwrite(r.buffer.data(),1,r.buffer.size(),r.file);
    Log("unlocker census page dump: "+std::to_string(kept)+" of "+std::to_string(pages.size())+" pages, "+std::to_string(g_vehicleLifetimes.size())+" vehicles, "+
        std::to_string(g_propLifetimes.size())+" props, "+std::to_string(g_characterLifetimes.size())+" characters");
    pages.clear();
}
#endif
static void CaptureCpuFrame()
{
    UCENSUS_ONLY(const bool censusDump=UnlockerCensus::pageSet.dumpDue; if (censusDump) { UnlockerCensus::pageSet.dumpDue=false; UnlockerCensus::tracking=true; }
        // A capture that returns early is not dumped: tracking stops and the next capture retries.
        struct CensusDumpGuard { bool on; ~CensusDumpGuard() { if (on) { UnlockerCensus::tracking=false; UnlockerCensus::pageSet.pages.clear(); UnlockerCensus::pageSet.dumpDue=true; } } } censusGuard{censusDump};)

    SelectedVehicleBinding car; CpuCameraBinding camera; uint64_t epoch=0;
    std::shared_ptr<CpuPresentationSnapshot> frame;
    CpuRibbonBuilds ribbons;
    { PresentationLock lock(&g_presentationLock); car=g_selectedVehicleBinding; camera=g_cpuCamera; epoch=g_cpuPresentationEpoch.load(); frame=AcquireCpuSnapshot(); ribbons=std::exchange(g_cpuRibbonBuilds,{}); }
    frame->epoch=epoch;
    frame->generation=ReadI64(g_callbackData+DataFrameGenerationOffset);
    LONG64 previous=-1,tick=-1; double alpha=0,stepSeconds=0,target=0,start=0,end=0;
    NativeCameraClock live;
    if (!ReadFrameClock(frame->generation,&previous,&tick,&alpha,&stepSeconds,&target,&start,&end) ||
        !ReadNativeCameraClock(&live) || live.tick!=tick ||
        std::fabs(live.stepSeconds-stepSeconds)>1e-7 || std::fabs(live.alpha-alpha)>1e-5)
    { PresentationLock lock(&g_presentationLock); g_pendingCpuSnapshot.reset(); return; }
    frame->clock={frame->generation,previous,tick,target,end,stepSeconds};
    UCENSUS_ONLY(const LONGLONG censusStart=UnlockerCensus::Now(); UCENSUS_ADD(Captures);)
    // Vehicle/prop destructors take this same lock before native teardown. Keep the
    // actor/model ownership walk and native COW touches inside that lifetime.

    PresentationLock ownershipLock(&g_presentationLock);
    // Cache region queries only within this joined, lifetime-locked capture;
    // never reuse readability across publications. Safe reads still guard data.
    // The NOS and tyre emitter walks below join this scope instead of
    // re-querying pages already certified under the same lock.
    CpuArrayReadScope readable;

    {

    CpuDiscoveryPublication discoveryPublication;
    CpuBootstrapVehicles();
    for(const auto& item:g_vehicleLifetimes)
    { uint64_t id=~0ull;if(CpuVehicleActor(item.first,&id))CaptureCpuVehicleRoot(*frame,item.first,id); }
    // Capture-local scratch keeps its capacity; g_presentationLock serializes captures.
    static std::vector<CpuModelBinding> bindings;
    static CpuSampleIndex bindingIndex,wheelBindingIndex,capturedTransforms;
    bindingIndex.clear(); wheelBindingIndex.clear(); capturedTransforms.clear();
    SelectedVehicleBinding current;
    if (!(car.component && ReadSelectedVehicleBinding(car.component,&current) &&
        current.actor==car.actor && current.actorId==car.actorId && current.physics==car.physics &&
        CpuCachedBindings(0,current.actor,{current.component,current.actor,current.physics,current.actorId},bindings,
            [&](auto& output){return CpuModelBindings(current,output);}))) bindings.clear();
    for (auto& binding:bindings) binding.lifetime={car.actor,0,car.actorId};

    for (size_t i=0;i<bindings.size();++i)
        (bindings[i].wheel ? wheelBindingIndex : bindingIndex).emplace(bindings[i].wheel ? bindings[i].transform : bindings[i].packet,i);
    for (auto& item:g_vehicleLifetimes)
    {
        uint64_t id=~0ull;
        if (!CpuVehicleActor(item.first,&id)) continue;
        if (item.second.actorId!=~0ull && item.second.actorId!=id)
        { CpuRetireOwner({item.first,0,item.second.actorId}); item.second={}; }
        item.second.actorId=id;
        bool valid=false;
        const auto& vehicle=CpuCachedBindingView(1,item.first,{item.second.actorId,item.second.component,item.second.componentTable,
            item.second.puzzle,item.second.body,item.second.bodyId},valid,
            [&](auto& output){return CpuVehicleModelBindings(item.first,item.second,output);});
        if(!valid)continue;
        for (const auto& entry:vehicle)
        {
            auto& index=entry.wheel ? wheelBindingIndex : bindingIndex;
            const uint64_t key=entry.wheel ? entry.transform : entry.packet;
            const auto found=index.find(key);
            const CpuHistoryOwner owner{item.first,0,id};
            if (found!=index.end())
            { auto& old=bindings[found->second].lifetime; if (!(old==owner)) old={}; continue; }
            index.emplace(key,bindings.size()); bindings.push_back(entry); bindings.back().lifetime=owner;
        }
    }
    const auto mergeOwned=[&](const std::vector<CpuModelBinding>& entries,const CpuHistoryOwner& owner)
    {
        for (const auto& entry:entries)
        {
            const auto inserted=bindingIndex.emplace(entry.packet,bindings.size());
            if (inserted.second) { bindings.push_back(entry); bindings.back().lifetime=owner; }
            else { auto& old=bindings[inserted.first->second].lifetime; if (!(old==owner)) old={}; }
        }
    };
    for (auto it=g_propLifetimes.begin();it!=g_propLifetimes.end();)
    {
        bool valid=false;
        const auto& prop=CpuCachedBindingView(2,it->first,{it->second.actor,it->second.actorId,it->second.revision},valid,
            [&](auto& output){return CpuPropModelBindings(it->first,it->second,output);});
        if(!valid) { it=g_propLifetimes.erase(it); continue; }
        mergeOwned(prop,{it->second.actor,it->first,it->second.actorId});
        ++it;
    }
    for (auto it=g_characterLifetimes.begin();it!=g_characterLifetimes.end();)
    {
        bool valid=false;
        const auto& character=CpuCachedBindingView(3,it->first,{it->second.actorId,it->second.revision},valid,
            [&](auto& output){return CpuCharacterModelBindings(it->first,it->second,output);});
        if(!valid) { it=g_characterLifetimes.erase(it); continue; }
        mergeOwned(character,{it->first,0,it->second.actorId});
        ++it;
    }

    {
        UCENSUS_ADD(Vehicles,g_vehicleLifetimes.size()); UCENSUS_ADD(Props,g_propLifetimes.size()); UCENSUS_ADD(Characters,g_characterLifetimes.size()); UCENSUS_ADD(Bindings,bindings.size());
        // Admission is a pure function of the native pose bytes. Bytes identical
        // to the previous capture's admitted sample need not be checked again.
        const CpuPresentationSnapshot* admitted=g_pendingCpuSnapshot && g_pendingCpuSnapshot->captured ? g_pendingCpuSnapshot.get() : nullptr;
        const bool skipSettledTouches=CpuAb::Enabled(CpuAb::SettledTouchBit);
        for (const auto& binding:bindings)
        {
            if (binding.wheel)
            {
                if (!g_cpuWheelTouch || !CpuResource(GameBuild::At(g_gameModuleBase, CpuWheelRootRva),binding.transform,true)) continue;
                uint64_t handle=binding.transform;
                const uintptr_t source=g_cpuWheelTouch(GameBuild::At(g_gameModuleBase, CpuWheelRootRva),&handle,true);
                CpuWheelSample sample; sample.handle=handle; sample.poseIdentity=binding.poseIdentity; sample.owner=binding.lifetime; sample.wheelActor=binding.wheelActor;
                if (source && SafeCopyFrom(source,&sample.native,sizeof(sample.native)))
                    frame->wheels.push_back(sample);
                continue;
            }
            const uintptr_t packet=CpuResource(GameBuild::At(g_gameModuleBase, 0x26da1c0),binding.packet,true);
            uint64_t transform=0; uintptr_t writable=0;
            if (!packet || !SafeRead(packet+0x18,&transform) || transform!=binding.transform ||
                !(writable=CpuResource(GameBuild::At(g_gameModuleBase, 0x26db030),transform,true))) continue;
            if (!binding.characterRoot) CaptureCpuPalette(packet,binding.poseIdentity,*frame,binding.lifetime);
            const auto existing=capturedTransforms.find(transform);
            if (existing!=capturedTransforms.end())
            {
                auto& sample=frame->transforms[existing->second];
                // The full native handle owns a transform shared by distinct
                // skinned actors. Keep one history observation per endpoint.
                if(sample.poseIdentity!=binding.poseIdentity)sample.poseIdentity=transform;
                if(!(sample.owner==binding.lifetime))sample.owner={};
                continue;
            }
            CpuTransformSample sample; sample.transform=transform; sample.poseIdentity=binding.poseIdentity; sample.owner=binding.lifetime; sample.characterRoot=binding.characterRoot;
            // Native first-write COW touch guarantees an observer refresh even on
            // zero-substep renders. It preserves native bytes and deduplicates
            // an already queued native write; no manual writer replay is needed.
            // The touch also queues the handle in the table's change list, and the
            // render thread re-uploads every listed model (0x169FD20 -> 0x169F140).
            // A transform presented at exactly these native bytes, still, for two
            // captures in a row already shows them, so it is read without a touch.
            // The capture it settles on and the next one are still touched.
            bool settled=false;
            if (skipSettledTouches)
            {
                const auto found=g_cpuTransformHistory.find(uint32_t(transform));
                settled=found!=g_cpuTransformHistory.end() && found->second.handle==transform && found->second.staticPose &&
                    found->second.staticFrames>=2 && SafeCopyFrom(writable,&sample.native,sizeof(sample.native)) &&
                    CpuSameNativePose(found->second.staticNative,sample.native);
                if (settled) UCENSUS_ADD(TouchSkipped);
            }
            const uintptr_t source=settled ? writable : g_cpuTouch(GameBuild::At(g_gameModuleBase, 0x26db030),&transform,true);
            float world[16];
            const auto previous=admitted ? admitted->byTransform.find(transform) : CpuSampleIndex::const_iterator{};
            if (source && (settled || SafeCopyFrom(source,&sample.native,sizeof(sample.native))) &&
                ((previous && !memcmp(admitted->transforms[previous->second].native.matrix,sample.native.matrix,0x50) && (UCENSUS_ADD(AdmissionSkipped),true)) ||
                 NativeTransformToWorldMatrix(sample.native,world)))
            {
                capturedTransforms.emplace(transform,frame->transforms.size());
                frame->transforms.push_back(sample);
            }
        }
    }
    }
    uint64_t cameraHandle=0;
    const uintptr_t packet=CpuResource(GameBuild::At(g_gameModuleBase, NativeCameraResourceRootRva),camera.handle,true);
    if (camera.owner && packet && SafeRead(camera.owner+0x60,&cameraHandle) && cameraHandle==camera.handle &&
        (
         SafeCopyFrom(packet+0x10,&frame->nativeCamera,sizeof(NativeCameraPose))) && NativeCameraPoseValid(frame->nativeCamera))
        frame->camera=camera;
    // Capture the tables that the native publication is about to expose. A
    // previous renderer iteration must never latch a not-yet-swapped frame.
    frame->transformTable=CpuNextPublishedTable(GameBuild::At(g_gameModuleBase, 0x26db030));
    frame->cameraTable=CpuNextPublishedTable(GameBuild::At(g_gameModuleBase, NativeCameraResourceRootRva));
    frame->paletteTable=CpuNextPublishedTable(GameBuild::At(g_gameModuleBase, CpuPaletteRootRva));
    frame->wheelTable=CpuNextPublishedTable(GameBuild::At(g_gameModuleBase, CpuWheelRootRva));
    if (epoch!=g_cpuPresentationEpoch.load() || !CpuInterpolationEnabled() || !g_presentationActive.load()) return;
    if (std::fabs(g_cpuTickStepSeconds-stepSeconds)>1e-9) { g_cpuVehicleRootHistory.clear(); g_cpuTransformHistory.clear(); g_cpuPaletteHistory.clear(); g_cpuWheelHistory.clear(); g_cpuCameraHistory={}; }
    g_cpuTickStepSeconds=stepSeconds;

    UCENSUS_ONLY(
        UCENSUS_ADD(Transforms,frame->transforms.size()); UCENSUS_ADD(Wheels,frame->wheels.size()); UCENSUS_ADD(Palettes,frame->palettes.size()); UCENSUS_ADD(VehicleRoots,frame->vehicleRoots.size());
        for (const auto& p:frame->palettes) UCENSUS_ADD(Bones,p.native.size());
        CensusRecordCapture(*frame,previous,tick,alpha,stepSeconds,target,start,end);
        const LONGLONG presentStart=UnlockerCensus::Now();)
    CpuPresentModels(*frame,tick,end,target);
    UCENSUS_ADD(PresentMicroseconds,std::uint64_t(UnlockerCensus::Microseconds(UnlockerCensus::Now()-presentStart)));
    CaptureCpuRibbons(*frame,ribbons);
    CaptureCpuTyreEmitters(*frame);
    CaptureCpuNosEmitters(*frame);
    UCENSUS_ADD(TyreEmitters,frame->tyreParticles.size()); UCENSUS_ADD(NosEmitters,frame->nosMounts.size());
    RetainCpuTyreParticleFrame(*frame);
    if (frame->camera.owner)
    {
        if (camera.owner!=g_cpuCamera.owner || camera.source!=g_cpuCamera.source || camera.handle!=g_cpuCamera.handle)
            frame->camera={};
        else
        {
            // Camera identity includes owner, source selection and full handle.
            static CpuCameraBinding historyIdentity;
            if (historyIdentity.owner!=camera.owner || historyIdentity.source!=camera.source || historyIdentity.handle!=camera.handle)
                g_cpuCameraHistory={};
            historyIdentity=camera;
            float world[16], presented[16]; CameraPoseToWorldMatrix(frame->nativeCamera,world);
            frame->cameraBlended=CpuInterpolate(g_cpuCameraHistory,camera.handle,world,tick,end,target,presented,RigidBasis);
            frame->presentedCamera=WorldMatrixToCameraPose(frame->nativeCamera,presented);
        }
    }
    else g_cpuCameraHistory={};
    // Producer join and clock validation have completed. Publish independently
    // of captured mesh count; effects must progress without native serialization.
    PublishCpuPresentationCohort(frame->generation,tick,end,stepSeconds);
    frame->captured=true;
    RetireCpuSnapshot(std::exchange(g_pendingCpuSnapshot,std::move(frame)));
    UCENSUS_ADD(CaptureMicroseconds,std::uint64_t(UnlockerCensus::Microseconds(UnlockerCensus::Now()-censusStart))); UCENSUS_CALL(CaptureDone);
    UCENSUS_ONLY(if (censusDump) { PresentationLock lock(&g_presentationLock); CensusDumpPages(); censusGuard.on=false; })
}
