#pragma once

// Cache traversal results, never native validity. Every dependency is replayed
// in order under the publication lifetime lock before a binding can be reused.
struct CpuDiscoveryDependency
{
    enum Kind { Read, Span, Resource, ResourceLive, ResourceField } kind=Read;
    uintptr_t address=0;
    // Read: captured bits; Resource*: full native handle; Span: unused.
    uint64_t value=0;
    // Read: byte count; Span: element count; Resource: resolved pointer value;
    // ResourceLive: whether the handle resolved at all; ResourceField: field bits.
    size_t size=0;
    // Span: element stride; ResourceField: whether resolve and field read succeeded.
    size_t stride=0;
    // Dependency: read/span success, or Resource* writable-table selection.
    bool result=false;
    // ResourceField: byte offset of the 8-byte field in the resolved object.
    uint32_t offset=0;
};
static_assert(sizeof(CpuDiscoveryDependency)==48);
static thread_local std::vector<CpuDiscoveryDependency>* g_cpuDiscoveryReads=nullptr;
template<class T> static bool CpuDiscoveryRead(uintptr_t address,T* value)
{
    static_assert(sizeof(T)==4 || sizeof(T)==8);
    const bool ok=SafeRead(address,value);
    if(g_cpuDiscoveryReads)
    {
        uint64_t bytes=0; memcpy(&bytes,value,sizeof(T));
        g_cpuDiscoveryReads->push_back({CpuDiscoveryDependency::Read,address,bytes,sizeof(T),0,ok});
    }
    return ok;
}
static bool CpuDiscoveryPtr(uintptr_t address,uintptr_t* value)
{ return CpuDiscoveryRead(address,value) && *value!=0; }
static bool CpuDiscoverySpan(uintptr_t address,size_t count,size_t stride)
{
    const bool ok=CpuArrayReadable(address,count,stride);
    if(g_cpuDiscoveryReads)g_cpuDiscoveryReads->push_back({CpuDiscoveryDependency::Span,address,0,count,stride,ok});
    return ok;
}
static uintptr_t CpuDiscoveryResource(uintptr_t root,uint64_t handle,bool writable)
{
    const uintptr_t value=CpuResource(root,handle,writable);
    if(g_cpuDiscoveryReads)g_cpuDiscoveryReads->push_back({CpuDiscoveryDependency::Resource,root,handle,size_t(value),0,writable});
    return value;
}
// For callers that use only whether a handle resolves. The writable table's
// object for a handle moves on each native COW touch (every capture touches
// transforms), so recording the pointer would invalidate the walk every frame.
static bool CpuDiscoveryResourceLive(uintptr_t root,uint64_t handle,bool writable)
{
    const bool live=CpuResource(root,handle,writable)!=0;
    if(g_cpuDiscoveryReads)g_cpuDiscoveryReads->push_back({CpuDiscoveryDependency::ResourceLive,root,handle,size_t(live),0,writable});
    return live;
}
// For callers that use only one field of the resolved object. Replay resolves
// the handle again and compares that field, not the moving writable object.
static bool CpuDiscoveryResourceRead(uintptr_t root,uint64_t handle,bool writable,uint32_t offset,uint64_t* value)
{
    const uintptr_t object=CpuResource(root,handle,writable);
    const bool ok=object && SafeRead(object+offset,value);
    if(g_cpuDiscoveryReads)
        g_cpuDiscoveryReads->push_back({CpuDiscoveryDependency::ResourceField,root,handle,ok ? size_t(*value) : 0,size_t(ok),writable,offset});
    return ok;
}
// Compact replay program: one 16-byte step per dependency, in recorded order. A
// successful scalar read replays from its step alone (address, width, captured
// bits); every other dependency names its full record. Per-capture replay then
// streams about a third of the records' bytes; order and checks are unchanged.
struct CpuDiscoveryStep { uint64_t tagged=0; uint64_t value=0; };
constexpr uint64_t kCpuStepWide=1ull<<63, kCpuStepFull=1ull<<62, kCpuStepAddress=(1ull<<47)-1;
struct CpuDiscoveryEntry
{
    std::vector<uint64_t> inputs;
    std::vector<CpuDiscoveryDependency> reads;
    std::vector<CpuModelBinding> bindings;
    // Derived from reads and rebuilt on use whenever their count differs (a rebuild
    // records a new traversal; tests build entries directly): the indices of the
    // successful Span reads for the page prefetch, and the compact replay steps.
    mutable std::vector<uint32_t> spans;
    mutable std::vector<CpuDiscoveryStep> steps;
    bool result=false;
    uint64_t lastCaptureId=0;
};
static void CpuDeriveDiscoverySteps(const CpuDiscoveryEntry& entry)
{
    if(entry.steps.size()==entry.reads.size())return;
    entry.steps.clear(); entry.spans.clear(); entry.steps.reserve(entry.reads.size());
    for(size_t i=0;i<entry.reads.size();++i)
    {
        const auto& d=entry.reads[i];
        if(d.kind==CpuDiscoveryDependency::Read && d.result && (d.size==8 || d.size==4) && d.address<=kCpuStepAddress)
            entry.steps.push_back({uint64_t(d.address)|(d.size==8 ? kCpuStepWide:0),d.value});
        else entry.steps.push_back({kCpuStepFull|uint64_t(i),0});
        if(d.kind==CpuDiscoveryDependency::Span && d.result)entry.spans.push_back(uint32_t(i));
    }
}
static std::map<std::pair<unsigned,uintptr_t>,CpuDiscoveryEntry> g_cpuDiscovery; // g_presentationLock
static uint64_t g_cpuDiscoveryCaptureId=0;
// Prime unique span pages in bounded batches before ordered dependency replay.
// Metadata queries do not dereference old owners. All native reads, resource
// identities and failed-span results are still checked in their original order.
struct CpuDiscoveryPageBatch
{
    PSAPI_WORKING_SET_EX_INFORMATION pages[64]{};
    unsigned used=0;
    void Flush()
    {
        if(used){UCENSUS_ADD(PageBatches);CpuValidatePageBatch(pages,used,false);}
        used=0;
    }
    // Queue the uncertified pages of one span. Metadata only; the ordered
    // CpuArrayReadable/CpuDiscoverySpan check still decides admission.
    void AddSpan(uintptr_t address,size_t count,size_t stride)
    {
        if(!g_cpuReadableSpans || !g_cpuUnreadableSpans || !count || !address || !stride ||
            count>(UINTPTR_MAX-address)/stride)return;
        const size_t pageSize=CpuMemoryPageSize();
        const uintptr_t end=address+count*stride;
        for(uintptr_t page=address-address%pageSize;page<end;)
        {
            if(const auto cached=g_cpuReadableSpans->Find(page)){page=cached;continue;}
            if(const auto cached=g_cpuUnreadableSpans->Find(page)){page=cached;continue;}
            unsigned i=0;for(;i<used;++i)if(uintptr_t(pages[i].VirtualAddress)==page)break;
            if(i==used)
            {
                UCENSUS_ADD(PagesQueued); pages[used++]={};pages[used-1].VirtualAddress=reinterpret_cast<void*>(page);
                if(used==std::size(pages))Flush();
            }
            if(page>UINTPTR_MAX-pageSize)break;
            page+=pageSize;
        }
    }
};
static thread_local bool g_cpuDiscoveryPrefetched=false;
static void CpuDiscoveryPrefetch(const CpuDiscoveryEntry& entry,CpuDiscoveryPageBatch* joined=nullptr)
{

    if(!g_cpuReadableSpans || !g_cpuUnreadableSpans)return;
    CpuDiscoveryPageBatch local;
    auto& batch=joined ? *joined:local;
    CpuDeriveDiscoverySteps(entry);
    for(const uint32_t i:entry.spans)
    { const auto& d=entry.reads[i]; if(d.kind==CpuDiscoveryDependency::Span && d.result)batch.AddSpan(d.address,d.size,d.stride); }
    if(!joined)batch.Flush();
}
// Replay a run of successful scalar reads in one exception scope. Returns the
// end of the matching run, SIZE_MAX on a changed value, or begin after a fault.
static size_t CpuReplayDiscoveryReadRun(const CpuDiscoveryStep* steps,size_t begin,size_t count)
{
    __try
    {
        size_t i=begin;
        for(;i<count && !(steps[i].tagged&kCpuStepFull);++i)
        {
            const auto& d=steps[i]; const uintptr_t address=uintptr_t(d.tagged&kCpuStepAddress);
            NATIVE_MEMORY_TOUCH(address,(d.tagged&kCpuStepWide)?8:4);
            const uint64_t bytes=(d.tagged&kCpuStepWide) ? *reinterpret_cast<const volatile uint64_t*>(address) :
                *reinterpret_cast<const volatile uint32_t*>(address);
            if(bytes!=d.value)return SIZE_MAX;
        }
        return i;
    }
    __except(EXCEPTION_EXECUTE_HANDLER) { return begin; }
}
static bool ValidateCachedOwnershipDependencies(const CpuDiscoveryEntry& entry)
{
    CpuDeriveDiscoverySteps(entry);
    if(!g_cpuDiscoveryPrefetched)CpuDiscoveryPrefetch(entry);
    UCENSUS_ONLY(UCENSUS_ADD(DependencyChecks,entry.reads.size()); for(const auto& d:entry.reads)
        { if(d.kind==CpuDiscoveryDependency::Read)UCENSUS_ADD(DependencyReads); else if(d.kind==CpuDiscoveryDependency::Span)UCENSUS_ADD(DependencySpans);
          else if(d.kind==CpuDiscoveryDependency::ResourceField)UCENSUS_ADD(DependencyFields); else UCENSUS_ADD(DependencyResources); })

    // After any fault, the remaining dependencies use the exact per-read path.
    bool exact=false;
    const auto& steps=entry.steps;
    for(size_t i=0;i<steps.size();++i)
    {
        if(!exact)
        {
            const size_t next=CpuReplayDiscoveryReadRun(steps.data(),i,steps.size());
            if(next==SIZE_MAX)return false;
            if(next==steps.size())break;
            if(next!=i){i=next-1;continue;}
            exact=!(steps[i].tagged&kCpuStepFull);
        }
        if(!(steps[i].tagged&kCpuStepFull))
        {
            // A successful scalar read, exact path.
            const uintptr_t address=uintptr_t(steps[i].tagged&kCpuStepAddress);
            uint64_t bytes=0; bool ok=false;
            if(steps[i].tagged&kCpuStepWide)ok=SafeRead(address,&bytes);
            else { uint32_t small=0;ok=SafeRead(address,&small);bytes=small; }
            if(!ok || bytes!=steps[i].value)return false;
            continue;
        }
        const auto& d=entry.reads[size_t(steps[i].tagged&~kCpuStepFull)];
        if(d.kind==CpuDiscoveryDependency::Span)
        { if(CpuArrayReadable(d.address,d.size,d.stride)!=d.result)return false; }
        else if(d.kind==CpuDiscoveryDependency::Resource)
        { if(CpuResource(d.address,d.value,d.result)!=d.size)return false; }
        else if(d.kind==CpuDiscoveryDependency::ResourceLive)
        { if((CpuResource(d.address,d.value,d.result)!=0)!=(d.size!=0))return false; }
        else if(d.kind==CpuDiscoveryDependency::ResourceField)
        {
            const uintptr_t object=CpuResource(d.address,d.value,d.result);
            uint64_t field=0;
            const bool ok=object && SafeRead(object+d.offset,&field);
            if(ok!=(d.stride!=0) || (ok && field!=d.size))return false;
        }
        else
        {
            uint64_t bytes=0;
            bool ok=false;
            if(d.size==8)ok=SafeRead(d.address,&bytes);
            else { uint32_t small=0;ok=SafeRead(d.address,&small);bytes=small; }
            if(ok!=d.result || bytes!=d.value)return false;
        }
    }
    return true;
}
template<class F> static const std::vector<CpuModelBinding>& CpuCachedBindingView(unsigned kind,uintptr_t owner,
    std::initializer_list<uint64_t> inputs,bool& result,F discover)
{
    auto& entry=g_cpuDiscovery[{kind,owner}];
    entry.lastCaptureId=g_cpuDiscoveryCaptureId;
    if(entry.inputs.size()==inputs.size() && std::equal(inputs.begin(),inputs.end(),entry.inputs.begin()) &&
        !entry.reads.empty() && ValidateCachedOwnershipDependencies(entry))
    { UCENSUS_ONLY(UnlockerCensus::Add(UnlockerCensus::Counter(UnlockerCensus::ViewHits0+(kind&3)));) result=entry.result;return entry.bindings; }
    UCENSUS_ONLY(UnlockerCensus::Add(UnlockerCensus::Counter(UnlockerCensus::ViewRebuilds0+(kind&3)));)
    entry.inputs.assign(inputs); entry.reads.clear(); entry.bindings.clear(); entry.spans.clear(); entry.steps.clear();
    struct Recording
    {
        std::vector<CpuDiscoveryDependency>* previous;
        Recording(std::vector<CpuDiscoveryDependency>& reads):previous(g_cpuDiscoveryReads){g_cpuDiscoveryReads=&reads;}
        ~Recording(){g_cpuDiscoveryReads=previous;}
    } recording(entry.reads);
    // A failed/throwing rebuild never leaves a reusable partial traversal.
    try { entry.result=discover(entry.bindings); }
    catch(...) { entry.reads.clear(); throw; }
    CpuDeriveDiscoverySteps(entry);
    result=entry.result;return entry.bindings;
}
template<class F> static bool CpuCachedBindings(unsigned kind,uintptr_t owner,
    std::initializer_list<uint64_t> inputs,std::vector<CpuModelBinding>& bindings,F discover)
{
    bool result=false;
    const auto& view=CpuCachedBindingView(kind,owner,inputs,result,discover);
    bindings=view;return result;
}
struct CpuDiscoveryPublication
{
    bool previousPrefetched=g_cpuDiscoveryPrefetched;
    CpuDiscoveryPublication()
    {
        ++g_cpuDiscoveryCaptureId;
        // Metadata only: no old native owner is dereferenced here. Share the
        // bounded batch across owners, then replay all dependencies in order.
        CpuDiscoveryPageBatch batch;
        for(const auto& item:g_cpuDiscovery)CpuDiscoveryPrefetch(item.second,&batch);
        batch.Flush();g_cpuDiscoveryPrefetched=true;
    }
    ~CpuDiscoveryPublication()
    {

        g_cpuDiscoveryPrefetched=previousPrefetched;
        // Discovery is only an acceleration of the current lifetime roster.
        // Entries not used by this publication have no reason to survive it.
        for(auto it=g_cpuDiscovery.begin();it!=g_cpuDiscovery.end();)
            if(it->second.lastCaptureId!=g_cpuDiscoveryCaptureId)it=g_cpuDiscovery.erase(it);else ++it;
    }
};
