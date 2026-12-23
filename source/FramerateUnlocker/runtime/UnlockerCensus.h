#pragma once

// Workload census and pose recorder for offline profiling (benchmarks/unlocker-cpu-ab). Only a
// build compiled with THECREW_UNLOCKER_CENSUS counts and records; in any other build every macro is
// empty. Per capture (CaptureCpuFrame) it counts the ownership discovery and validation work, page
// metadata queries, captured samples, emitter walks, producer calls and provider reads, and every
// kWindow captures writes averages to %LOCALAPPDATA%\TheCrewFramerateUnlocker\unlocker-census.log.
// The recorder writes each capture's frame clock and, whenever the native bytes change (new physics
// tick or same-tick correction), every captured transform, wheel and bone palette, to 10-second files
// unlocker-record-HHMMSS.bin beside the log (at most kRecordFiles). Counting adds locked increments
// and file writes to the capture: a census build is for counting, not for timing.
#ifdef THECREW_UNLOCKER_CENSUS
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
namespace UnlockerCensus
{
enum Counter
{
    Captures, CaptureMicroseconds, PresentMicroseconds, Vehicles, Props, Characters, VehicleRoots, Bindings,
    ViewHits0, ViewHits1, ViewHits2, ViewHits3, ViewRebuilds0, ViewRebuilds1, ViewRebuilds2, ViewRebuilds3,
    DependencyChecks, DependencyReads, DependencySpans, DependencyResources, DependencyFields,
    PagesQueued, PageBatches, PageQueries, PagesQueried, ColdQueries, ArrayChecks, ResourceCalls,
    Transforms, AdmissionSkipped, Wheels, Palettes, Bones, StaticFast, FullPath,
    TyreEmitters, NosEmitters, ProducerCalls, ProviderReads, ProviderPrivate, TouchSkipped, Count
};
static const char* const names[Count] = {
    "captures", "capture_us", "present_us", "vehicles", "props", "characters", "vehicle_roots", "bindings",
    "view_hits_car", "view_hits_vehicle", "view_hits_prop", "view_hits_character",
    "view_rebuilds_car", "view_rebuilds_vehicle", "view_rebuilds_prop", "view_rebuilds_character",
    "dependency_checks", "dependency_reads", "dependency_spans", "dependency_resources", "dependency_fields",
    "pages_queued", "page_batches", "page_queries", "pages_queried", "cold_queries", "array_checks", "resource_calls",
    "transforms", "admission_skipped", "wheels", "palettes", "bones", "static_fast", "full_path",
    "tyre_emitters", "nos_emitters", "producer_calls", "provider_reads", "provider_private", "touch_skipped"};
constexpr std::uint64_t kWindow = 1000;
static std::atomic<std::uint64_t> totals[Count];
static void Add(Counter c, std::uint64_t n = 1) { totals[c].fetch_add(n, std::memory_order_relaxed); }
static std::wstring Folder()
{
    wchar_t base[MAX_PATH]{}; const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (!length || length >= MAX_PATH) return L"";
    std::wstring dir = std::wstring(base) + L"\\TheCrewFramerateUnlocker"; CreateDirectoryW(dir.c_str(), nullptr); return dir;
}
static void Log(const std::string& line)
{
    static const std::wstring path = Folder() + L"\\unlocker-census.log";
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"ab") || !f) return;
    SYSTEMTIME t{}; GetLocalTime(&t);
    std::fprintf(f, "%02u:%02u:%02u.%03u %s\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, line.c_str()); std::fclose(f);
}
// After each capture (CaptureCpuFrame, g_presentationLock held).
static void CaptureDone()
{
    if (totals[Captures].load(std::memory_order_relaxed) < kWindow) return;
    const double n = double(totals[Captures].exchange(0, std::memory_order_relaxed));
    std::string line = "unlocker census per capture (" + std::to_string(std::uint64_t(n)) + " captures):";
    for (int i = 1; i < Count; ++i)
    {   char item[64]; std::snprintf(item, sizeof(item), " %s %.2f", names[i], double(totals[i].exchange(0, std::memory_order_relaxed)) / n); line += item; }
    Log(line);
}
inline LONGLONG Now() { LARGE_INTEGER t{}; QueryPerformanceCounter(&t); return t.QuadPart; }
inline double Microseconds(LONGLONG ticks) { static const double f = [] { LARGE_INTEGER q{}; QueryPerformanceFrequency(&q); return double(q.QuadPart); }(); return double(ticks) * 1e6 / f; }

// ---- pose recorder ----------------------------------------------------------------------------
// File: "TCUR" u32 version, then per capture: u32 'CAPT', i64 generation, previous tick, tick,
// f64 alpha, step, target, start, end, u32 transforms, wheels, palettes, u32 flags (1: samples
// follow). Samples: transforms {u64 handle, pose identity, owner actor, u8 character root, 96 bytes},
// wheels {u64 handle, pose identity, owner actor, 304 bytes}, palettes {u64 handle, pose identity,
// owner actor, u32 bones, 64 bytes each}.
constexpr unsigned kRecordFiles = 8; constexpr double kRecordSeconds = 10.0, kRecordDelaySeconds = 15.0;
// THECREW_UNLOCKER_RECORD_DELAY (seconds) overrides the delay: the offline replay sets 0 so its
// census timing carries the same recorder cost as the in-game windows it is compared with.
inline double RecordDelaySeconds()
{
    static const double seconds = [] { char value[32]{}; const DWORD n = GetEnvironmentVariableA("THECREW_UNLOCKER_RECORD_DELAY", value, sizeof(value));
                                       return n && n < sizeof(value) ? std::atof(value) : kRecordDelaySeconds; }();
    return seconds;
}
struct Recorder
{
    FILE* file = nullptr; unsigned files = 0; LONGLONG started = 0; std::uint64_t lastHash = 0; std::vector<char> buffer;
    void Put(const void* p, size_t n) { const char* c = static_cast<const char*>(p); buffer.insert(buffer.end(), c, c + n); }
    template<class T> void Put(const T& v) { Put(&v, sizeof(v)); }
};
static Recorder recorder;
// Pages read by one capture (dumped with the recording, for an offline replay at their addresses).
struct PageSet { std::vector<std::uintptr_t> pages; bool dumpDue = false; };
static PageSet pageSet;
static thread_local bool tracking = false;
inline void Touch(std::uintptr_t address, size_t bytes)
{
    if (!tracking || !address) return;
    if (bytes > (1u << 20)) bytes = 1u << 20;
    const std::uintptr_t last = (address + (bytes ? bytes : 1) - 1) & ~std::uintptr_t(0xfff);
    for (std::uintptr_t page = address & ~std::uintptr_t(0xfff); page <= last; page += 0x1000) pageSet.pages.push_back(page);
}
static std::uint64_t Hash(std::uint64_t h, const void* p, size_t n)
{ const auto* b = static_cast<const unsigned char*>(p); for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 0x100000001b3ull; return h; }
}
#define NATIVE_MEMORY_TOUCH(address, bytes) UnlockerCensus::Touch(std::uintptr_t(address), size_t(bytes))
#define UCENSUS_ADD(counter, ...) UnlockerCensus::Add(UnlockerCensus::counter, ##__VA_ARGS__)
#define UCENSUS_CALL(function, ...) UnlockerCensus::function(__VA_ARGS__)
#define UCENSUS_ONLY(...) __VA_ARGS__
#else
#define UCENSUS_ADD(counter, ...) ((void)0)
#define UCENSUS_CALL(function, ...) ((void)0)
#define UCENSUS_ONLY(...)
#endif
