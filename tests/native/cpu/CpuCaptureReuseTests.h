#pragma once
namespace CpuCaptureReuseTests
{
using namespace IntegratedController;
static void Check()
{
    // A liveness-only dependency survives the writable object moving on a
    // native COW touch, but still rejects a recycled or released handle.
    alignas(8) uint8_t objectA[16]{},objectB[16]{};
    uintptr_t entries[1]{uintptr_t(objectA)};
    uint32_t generations[1]{5};
    struct { uintptr_t entries; uint32_t count,pad; uintptr_t generations; } table{uintptr_t(entries),1,0,uintptr_t(generations)};
    uintptr_t root[4]{0,0,uintptr_t(&table),0};
    const uint64_t handle=(uint64_t(5)<<32)|0;
    CpuDiscoveryEntry live,pointer;
    {
        std::vector<CpuDiscoveryDependency> reads;
        const auto previous=g_cpuDiscoveryReads; g_cpuDiscoveryReads=&reads;
        assert(CpuDiscoveryResourceLive(uintptr_t(root),handle,true));
        assert(CpuDiscoveryResource(uintptr_t(root),handle,true)==uintptr_t(objectA));
        g_cpuDiscoveryReads=previous;
        assert(reads.size()==2 && reads[0].kind==CpuDiscoveryDependency::ResourceLive);
        live.reads={reads[0]}; pointer.reads={reads[1]};
    }
    { CpuArrayReadScope scope; assert(ValidateCachedOwnershipDependencies(live) && ValidateCachedOwnershipDependencies(pointer)); }
    entries[0]=uintptr_t(objectB);
    { CpuArrayReadScope scope; assert(ValidateCachedOwnershipDependencies(live) && !ValidateCachedOwnershipDependencies(pointer)); }
    generations[0]=6;
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(live)); }
    generations[0]=5; entries[0]=0;
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(live)); }
    // A recorded dead handle must not silently become admissible later.
    CpuDiscoveryEntry dead; dead.reads={{CpuDiscoveryDependency::ResourceLive,uintptr_t(root),handle,0,0,true}};
    { CpuArrayReadScope scope; assert(ValidateCachedOwnershipDependencies(dead)); }
    entries[0]=uintptr_t(objectA);
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(dead)); }

    // A field-only dependency follows the moving writable packet and checks the
    // one field the walk used; a changed field or released handle invalidates.
    struct alignas(8) Packet { uint64_t pad[3]; uint64_t transform; } packetA{{},0x1234},packetB{{},0x1234};
    entries[0]=uintptr_t(&packetA);
    CpuDiscoveryEntry field;
    {
        std::vector<CpuDiscoveryDependency> reads;
        const auto previous=g_cpuDiscoveryReads; g_cpuDiscoveryReads=&reads;
        uint64_t transform=0;
        assert(CpuDiscoveryResourceRead(uintptr_t(root),handle,true,0x18,&transform) && transform==0x1234);
        g_cpuDiscoveryReads=previous;
        assert(reads.size()==1 && reads[0].kind==CpuDiscoveryDependency::ResourceField && reads[0].offset==0x18);
        field.reads=reads;
    }
    entries[0]=uintptr_t(&packetB);
    { CpuArrayReadScope scope; assert(ValidateCachedOwnershipDependencies(field)); }
    packetB.transform=0x1235;
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(field)); }
    packetB.transform=0x1234; generations[0]=7;
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(field)); }
    CpuDiscoveryEntry missing; missing.reads={{CpuDiscoveryDependency::ResourceField,uintptr_t(root),handle,0,0,true,0x18}};
    { CpuArrayReadScope scope; assert(ValidateCachedOwnershipDependencies(missing)); }
    generations[0]=5;
    { CpuArrayReadScope scope; assert(!ValidateCachedOwnershipDependencies(missing)); }

    // A nested walk inside the capture's scope reuses its certified pages.
    const size_t page=CpuMemoryPageSize();
    auto* memory=static_cast<uint8_t*>(VirtualAlloc(nullptr,4*page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)); assert(memory);
    for(size_t offset=0;offset<4*page;offset+=page)memory[offset]=1;
    g_cpuPageValidationTest={};
    {
        CpuArrayReadScope capture;
        assert(CpuArrayReadable(uintptr_t(memory),4*page,1) && g_cpuPageValidationTest.queries==1);
        { CpuArrayReadScope nested; assert(CpuArrayReadable(uintptr_t(memory+page),8,8)); }
        assert(g_cpuPageValidationTest.queries==1);
    }
    { CpuArrayReadScope next; assert(CpuArrayReadable(uintptr_t(memory+page),8,8)); }
    assert(g_cpuPageValidationTest.queries==2); // Never carried into the next capture.
    // Separate arrays primed together cost one query; ordered checks then hit
    // the cache, and an inaccessible primed page is still rejected.
    g_cpuPageValidationTest={};
    DWORD old=0; assert(VirtualProtect(memory+3*page,page,PAGE_NOACCESS,&old));
    {
        CpuArrayReadScope capture; CpuDiscoveryPageBatch batch;
        batch.AddSpan(uintptr_t(memory),2,0x18); batch.AddSpan(uintptr_t(memory+2*page),4,8);
        batch.AddSpan(uintptr_t(memory+3*page),1,8); batch.AddSpan(uintptr_t(memory+16),1,8);
        assert(batch.used==3); batch.Flush();
        assert(g_cpuPageValidationTest.queries==1 && g_cpuPageValidationTest.pages==3);
        assert(CpuArrayReadable(uintptr_t(memory),2,0x18) && CpuArrayReadable(uintptr_t(memory+2*page),4,8));
        assert(!CpuArrayReadable(uintptr_t(memory+3*page),1,8) && g_cpuPageValidationTest.queries==1);
    }
    assert(VirtualProtect(memory+3*page,page,old,&old));
    assert(VirtualFree(memory,0,MEM_RELEASE));
    g_cpuPageValidationTest={};

    // Producer inputs reuse their own spare, recycled; presentation spares never
    // receive them, and a snapshot a reader still holds is never reused.
    auto savedSpares=std::move(g_cpuSnapshotSpares); g_cpuSnapshotSpares.clear();
    auto savedInputs=std::exchange(g_cpuProducerInputs,{}); auto savedProducer=std::exchange(g_cpuProducerSpare,{});
    {
        auto producer=std::make_shared<CpuPresentationSnapshot>();
        producer->phase=CpuFramePhase::ProducerInputs; producer->surfaceEmittersByState[7]=9;
        const auto* address=producer.get();
        RetireCpuSnapshot(producer); assert(g_cpuSnapshotSpares.empty());
        g_cpuProducerInputs=std::move(producer); RetireCpuProducerInputs();
        assert(!g_cpuProducerInputs && g_cpuProducerSpare.get()==address);
        auto reused=AcquireCpuProducerSnapshot();
        assert(reused.get()==address && !g_cpuProducerSpare && reused->phase==CpuFramePhase::Presentation &&
            reused->surfaceEmittersByState.size()==0 && reused->surfaceEmittersByState.find(7)==reused->surfaceEmittersByState.end());
        std::shared_ptr<const CpuPresentationSnapshot> held=reused;
        g_cpuProducerInputs=std::move(reused); RetireCpuProducerInputs();
        assert(AcquireCpuProducerSnapshot().get()!=address); // Still referenced by a reader.
    }
    g_cpuSnapshotSpares=std::move(savedSpares); g_cpuProducerInputs=std::move(savedInputs); g_cpuProducerSpare=std::move(savedProducer);

    // Flat state index keeps unordered_map's operator[] and first-wins emplace.
    CpuSampleIndex index;
    assert(index.emplace(3,30).second && !index.emplace(3,31).second && index.find(3)->second==30);
    index[3]=0; assert(index.find(3)->second==0);
    index[4]=40; assert(index.size()==2 && index.find(4)->second==40);
    puts("PASS: capture reuse keeps liveness-only resource replay exact, checks field-only packet dependencies, shares and batches readability within one capture only, reuses a dedicated producer snapshot and keeps the flat emitter index semantics");
}
}
