# Regression coverage

`CpuInterpolationTests` covers every rigid-prop type, including teardown through the
shared actor destructor, the binding each requires, and exclusion of keyframed and
animated bodies. Characters check tick-rate root interpolation with
native palettes, render-cadence root passthrough and its recovery, attached or inactive
exclusion, identity reseeding and teardown. Ribbon cases compare the analytic first-key
weights with an independent native spline copy at two shapes, require unchanged far
vertices and native mesh bytes, exact reader and identity for private delivery, nearest
vehicle anchoring, and native fallback for changed vertices, missing, distant, unblended or
stationary anchors, hidden meshes and unsupported shapes.

`TrainMotionTests` feeds a whole-millisecond clock over uneven frames and bounds the
resulting speed and offset, then covers restarts on a jump, reversal or nonfinite input,
settling at a stop, native bounds, native passthrough when disabled or given an unusable
step, the state table's bound, the stub's use of the caller's XMM8, and hook validation on
both builds.

`SurfaceWorldMotionTests` checks removal of emitter-follow displacement from
owned tyre/surface smoke and spray while retaining independent world velocity,
native simulation descriptors and birth displacement. It covers partial and
age-dependent following inputs, active/released ownership, body spray and native
fallback for NOS, local-space, stale, ambiguous and foreign operator/state inputs.
The captured type-5 cloud's sixteen-point movement curve is replayed at five
particle ages, including released ownership; type 6 and NOS remain excluded.
Lifecycle cases keep the finalized presentation at N-1 while consuming global
producer inputs for N, require identical published physics-clock fields, reject
old/future generations and epoch/clock mismatches, and expire producer inputs at
join. The shared cohort suite checks matching producer/presentation clocks over
zero-step frames, duplicate publication, gaps and timeline resets.

`SurfaceProducerLifecycleTests` exercises the native producer dispatch after a
render join, active-to-released handoff with a cleared asset key, and retired-list
compaction. Old queue bindings fail validation before dispatch refreshes the
shared input phase. Generation mismatches retain native movement; successful
refreshes preserve the global clock, finalized presentation and birth displacement.

`NosTailPresentationTests` runs within the NOS fixture in HookSafetyTests. It
checks final world-space flare alignment after emission stops, using the
remaining simulation-to-presentation displacement, unchanged native data and
quad shape, exact particle slots/callers, native fallback for detached/partial
movement curves, stale frames, changed state/buffers and invalid curve ranges.

`TyreSmokePresentationTests` runs within HookSafetyTests. It checks active
wheel-to-emitter ownership, private placement and displacement continuity across
renders without a physics step, repeated consumption, native delay timers,
released tails, stale identities/frames and disagreeing wheel variants.
`TyreSmokeRenderTests` exercises the exact matrix and camera reader callers,
both coordinate modes, native camera/origin delivery between physics ticks and
unchanged native matrices/constants. Twelve consecutive recorded frames
reproduce held native origins while the presented camera advances; camera
constants remain native. It also covers release into the retired queue,
cleared asset keys, absent wheel resources and native simulation fallback
during history warmup. NOS/exhaust camera correction has separate coverage.
`TyreSmokeTailTests` replays six captured retired-burnout emitter endpoints with
a synthetic 240 Hz presentation clock. It checks the active/released handoff,
a missed simulation callback during release, resumed displacement, stationary
detached tails while the wheel moves,
missing wheel resources, removed references, recycled identities and history gaps.
`TyreSmokeParticleTests` replays captured per-particle world centers through the
exact six-argument native sprite writer caller at 240 FPS. It checks render-time
position capture without a second physics interpolation, unchanged sprite shape and other
arguments, private input lifetime, a release-time render gap, newborn/reused IDs,
foreign/local-space fallback and native-exception scope restoration.
Shared particle-reader cases reject nonfinite headers/positions, float-sum
overflow and duplicate IDs. Worker cases cover invalid clocks/counts, nested
scope restoration and snapshot ownership release after native exceptions.
The newborn-entry regression replays particle 413 from frames 14664–14671 of
the projection capture across the physics boundary. It checks unchanged native
motion, native data and quad shape without an entry delay or easing.
A separate endpoint-timing regression replays particle 54 from 48 consecutive
capture frames (54850–54897), including renders without physics steps. Delivered
positions and displacement must match the native CPU trajectory on every frame;
a control replay shows the former physics-end timestamp rule fails that check.
Joined-capture tests advance native particle positions after publication and
consume the same snapshot repeatedly. Delivered centres must retain the CPU
selection, while native particle memory and quad shape remain unchanged by delivery.
Large-world precision coverage preserves the native base/offset pair and checks
monotonic 0.5 mm motion through capture and final quad delivery
near the recorded 46/54 km coordinates.
`TyreSmokeLatePlacementTests` covers late attachment publication, displacement
continuity, a recorded ~49-centimetre burnout update at large world coordinates
and teleport rejection.

`NosFlamePresentationTests` also runs within HookSafetyTests. It checks nested
NitroFX ownership, exhaust offsets under body translation and rotation, shared
private-emitter continuity, reference removal/reuse, reparenting and conflicting
body transforms.

The NOS regression also replays a parent and emitter advancing after snapshot
capture while the published native body resource stays unchanged. It checks
that the final exhaust point follows the presented body and that previous-frame
displacement uses the offset actually delivered.
Distinct submesh origins must agree at capture without causing the selected
transform's late correction to be rejected; a missing selected transform fails closed.
The recorded frame-38875 body pair covers split-origin rounding at free-roam
world coordinates and still rejects a conflicting 25-centimetre body offset.
The render regression executes the exact native matrix and camera reader callers, checks
local-space translation/rotation and camera-relative origin with unchanged native inputs, world-space
fallback, surviving local particles after emission stops, stale frames, nested
job storage and SEH scope restoration.
It also checks native local-space simulation, preservation of every other job
constant, non-blended cameras and foreign-view origin rejection.
Local- and world-space exhaust jobs share camera-origin selection; world-space
render matrices remain native and unknown coordinate modes fall back completely.
`NosDamagedMountTests` adds a synthetic rear bumper that drops and swings
independently of the chassis, then combines its motion with body turning.
It covers renders between physics ticks, late mount publication, authored mount
offsets, dirty/missing/reallocated/recycled bindings and bounded history lifetime.
A recorded broken-bumper mount also checks the native matrix composition ABI.
The bumper regression includes a render model whose native origin and rotation
differ from the binding actor, checking both a stationary and a turning model
for double-applied pivot offsets.

Run the canonical build from the project root:

~~~powershell
cmd /c "build\build-scripts\build_TheCrew.FramerateUnlocker.bat"
~~~

Require exit code 0 and BUILD CHECK: PASS. The script runs the independent
portable-core checks before compiling and running the six
framerate suites before building/deploying that ASI, using the same MinHook C
objects. It then invokes the standalone graphics, intro and proxy builds with
their own checks. A failing stage stops the build; deployment is sequential,
so a later failure can occur after an earlier plugin has been deployed.

The [portable interpolator checks](interpolator/README.md) run independently of
the native integration fixtures.

## Fixture directories

Suite entry points remain in this directory. Native fixtures are grouped under
`native/cpu`, `native/hooks`, `native/plugins` and `native/presentation`.
Historical helpers are under `reference`, with later-light correction under
`reference/light-correction`. Portable checks remain under `interpolator`.
The hook-chain fixture DLL source is `native/hooks/NativeHookChainFixture.cpp`.

## Framerate suites

Each executable includes FramerateUnlockerHarness.h, which selects historical
reference compatibility and includes the production TheCrew.FramerateUnlocker.cpp
entry point. Production does not define test compatibility switches.

| Suite | Coverage |
| --- | --- |
| ShadowCameraTests | Native cascade/receiver coherence, solar timeline and exception restoration; historical camera-cohort fallback is isolated in LegacyShadowCameraFixtures. Live CPU-selected shadow inputs are also covered by HookSafetyTests. |
| ScreenSpaceFlareTests | Generic CPU-camera projection/depth, direct native vehicle flares, identity guards, native attributes, visibility and fallback. |
| SceneRenderAnimationTests | Recorded scene repeats, latest endpoint selection, history views, sparse intervals, cohort ordering and camera upload/projection behavior. |
| MatrixInterpolationTests | Analytic quaternion, scale and reflection cases, split-coordinate precision, endpoint guards and reference-kernel comparisons. |
| RepeatedSceneUploadTests | Repeated-upload identity, endpoint correction, bounded gap repair, lookup and single-slot reference comparisons. |
| HookSafetyTests | Executed hooks, memory/publication safety, native upload routing, camera/minimap/light presentation, network-worker repair, FPS settings and storage. |

## Current behavior and historical references

Production symbols use responsibility-based names: CpuPresentationSnapshot,
CpuTransformSample, SelectedVehicleBinding, LightSourceInterpolation and
PresentationFrameClock. QueueForFinalization queues cohort work; it does not
refresh inactivity age. Actor IDs, pose identities, frame generations, native
resource generations, capture IDs and reset epochs have separate meanings.

Legacy-prefixed fixtures and reference/light-correction preserve removed
GPU association, shadow-camera fallback and later light-correction behavior.
Their passing results validate historical references, not installed runtime
features. The six suite filenames remain stable canonical build entry points.
Frozen reference fixtures retain their original source; the test-only
PresentationNamingCompatibility adapter supplies names for the current harness.

## HookSafetyTests fixtures

- StartupFeatureTests verifies that unavailable optional hooks leave core
  presentation activation independent of minimap installation.
- BatchBuildTests runs the batch-build entry sort port against the real
  `MSVCR110!qsort` with the game's own comparator bytes made executable. It covers
  25 sizes and 16 tie, presorted, reversed and all-equal patterns per comparator,
  and requires identical permutations. The comparators agree value for value,
  including wrapping group differences and NaN distances. It also checks that the
  detour forwards other comparators, other widths and null arrays, and that
  installation through a stand-in image hooks only matching comparator code. When
  MSVCR110.dll is absent it prints a note and checks only the comparators.
- ViewResourceTests copies the game's render-target hazard block (0x1639540 to
  0x1639748) into executable memory, closes it with the function's own epilogue,
  and runs it native and patched with the plugin's stubs on 2,000 random binding
  states with fake views that share resources. State bytes and every reference
  count must match, a new epoch must re-ask, and the patched block must ask far less
  often. It also checks the stub bytes, the creation epoch and, in a test build, the
  switch-off path.
- RecordInitTests copies the game's render-record allocator (0x165A5B0), points its
  refill and memset calls at stand-ins, and runs it against the record-init skip on
  5,000 random allocator states. These cover seven alignments, exact fits and one-byte
  shortfalls. Both must return the same record and leave the same cursor and end, and
  the game's initialisation must stay inside the record. After the consume's
  0xB8-byte template copy both arenas must be identical. In a test build it also
  checks that bit 22 is on by default and that with the switch off the game's
  allocator initialises.
- JobPoolsTests checks the job-pool rules on synthetic pool states and the game's ring layout. A
  pool's work is an active current set or a set queued behind it, read from the ring head across its
  end; a handed-out current set and the set being pushed do not count. A set moves to pool 1 only while
  pool 0's work includes a chain (a set with a barrier item) and pool 1 has none; a busy pool 0 without
  a chain keeps it. It never moves while it is active, while the pool it leaves still holds it, or with fewer
  per-worker events than pool 1 has workers. It then copies the game's batch-build submit site
  (0x16EA8FE-0x16EA93E), submit (0x1606C40), job-set constructor, event setup, next-set function and
  push into a stand-in image. Install must refuse a changed byte at the start, middle or end of each.
  It installs into the copy and runs the site from a caller with the game's frame layout, through the
  hook, into the game's submit, with stand-ins only for the item growth and the push. Every push must
  reach the pool the rules chose, with the item and arguments the game's submit writes without the
  hook. Also covered: the set selection at rbp+0x198, a game-made pool-1 set, and a set the game makes
  again for pool 1 at a known address. In a test build bit 28 must be on by default and must send a
  moved set back when switched off.
- FieldCopyTests checks the constant-buffer field copy (bit 31, on by default in a test build). It
  copies the game's uploader (0x163D370-0x163D454) and the protector's memcpy stub (0xF96082) into a stand-in image.
  - **Installing:** a changed byte in the uploader after its first five bytes, or in the stub, must
    refuse the install. A changed first byte, where another plugin may hook, must not.
  - **The uploader runs for real** through the hooked CALL, with the table and renderer globals at their
    addresses, a fake immediate context (Map with WRITE_DISCARD, Unmap) and a stand-in for the stub.
    Every field must land in the mapped buffer and the layout's dirty bits must clear.
  - **In a test build:**
    - with the switch on, the stub sees only the sampled comparisons;
    - a stub that changes a byte is counted as a mismatch;
    - with the switch off, every field goes to the stub.
  - Overlapping ranges always go to the stub.
- TaskGateTests also checks the load budget (bit 25): the frame-window median
  ignores windows over 50 ms; two heavy windows 1000.15 ms apart set the rhythm, a
  heavy window within 3 ms of the prediction confirms it and four misses drop it; a
  wait near a predicted window holds at most 10 ms; a late call waits once per due
  run; nothing waits deep into a window, at a 16 ms usual window, before the rate is
  set or before any handoff; and a skill run waits only within its tick period. A due
  countdown run in a heavy frame waits one iteration and then runs with both calls'
  steps; in a test build it runs at once with the switch off.
- TaskGateTests also checks the store service's update 0x343670 (bit 27): its table
  entry (list +0x268, slot 1, the five-byte protector jump) and that it alone runs
  native in menus. It skips within its interval when no menu shows, and runs at once
  when a menu may be showing, when the menu signal is stale or when none exists, each
  run seeing the steps summed since the last. In a test build bit 27 is on by default
  (released), and with it off every call runs and reads the real step. GameBuildTests
  checks its Steam address 0x341290 and Steam stub bytes.
- PlayerTagPresentationTests captures a native vehicle-bound Flash label with a
  valid null optional pose, rejects unsupported pose/ancestor modes, and checks
  four render phases against one unchanged native batch. It also covers private
  position writes, rotated anchors, latched snapshots, identity/epoch changes,
  changed records and ambiguous batch sharing. Vehicle hologram cases cover
  dashboard/HUD class admission, the observed dashboard/mecha/body/bike chain
  with mixed `0x1C3`/`0x1E7`/`0x1E3` binding flags, small panel scale, four render
  phases, missing attachment bits and broken reciprocal links, rotation and
  position rebasing, cycle rejection, reused capture output, malformed poses
  and unchanged native geometry, flags and spans.
- CpuInterpolationTests retains distinct skin palettes for shared world
  transforms, observes each transform once, and exercises both avatar classes
  at 120, 125, 130 and 250 km/h using synthetic fixed-step endpoints.
  Its camera fixture also reproduces the main-view build before renderer entry
  and before snapshot latching, including zero-substep renders, stale epochs and
  generations, unpublished tables, owner reuse, foreign packets, native-byte
  changes, original-ABI fallback and preservation of an already latched frame.
  Large-world camera cases preserve the full split position, rotation and opaque
  W lanes while keeping high-only frustum origins within float precision at
  120, 125, 150 and 250 km/h, without modifying the native camera input.
- CpuAdmissionTests checks retained transform/wheel/bone histories across missed
  captures, generation and owner changes, invalid poses, deep/wide cyclic
  hierarchies, 2,049 bindings per owner, 4,097 vehicles, and 133,121 bones.
  Native span, palette capacity, timestamp and teleport guards remain covered.
- CpuHistoryPruningTests checks the combined 60-tick/one-second expiry boundary,
  pauses, active stationary poses, generation/null-slot retirement in both native
  buffers, failed reads, owner destruction and sharing, snapshot independence,
  repeated slot churn, incremental scans and hash-table memory reclamation.
- EffectPopulationTests crosses the former point/projector/source/emitter and
  sun/shadow owner limits, bridges missed generations, preserves held stationary
  samples and snapshot caps, and checks combined 60-tick/one-second retirement
  plus superseded same-tick candidate cleanup. Native provider identity, packet
  layout, camera matching, ambiguity and cut guards retain their own fixtures.
- Historical LightConsumptionScalingTests checks that 8,192 unrelated native providers do
  not rescan light-record payloads, that full validation still distinguishes or
  rejects duplicate identities, and that growing submission chains retain
  collisions and ordering across generation resets.
- CallbackPublicationTests, MinHookMemoryTests and MinHookPatchTests exercise
  executable/read-only code publication, non-executable metadata, allocation
  and protection failures, cache flushing, rollback, thread instruction-pointer
  handling, teardown and reuse.
- NativeHookChainTests loads two DLLs built from NativeHookChainFixture.cpp,
  each with its own MinHook instance. It checks both installation orders,
  either plugin alone, native caller retention, exceptions and rollback.
- LegacyUploadRoutingTests preserves historical provider admission and routing coverage.
  MinimapPresentationTests checks the current native minimap path, identity,
  native input preservation and fallback.
- LightSourceInterpolationTests covers source translation/rotation, native
  rebuilding, identity, authored fields, restoration and invalid-input fallback.
  Historical AmbientProjectorPresentationTests and PointLightPresentationTests exercise
  camera alignment, split-coordinate precision, verified native submission
  pairs, shared hooks, provider retention and delayed delivery.
- Historical SameFrameLightUploadsTests uses WARP buffers to check uploads arriving before
  camera publication. LightGenerationBoundaryTests covers retained static
  sources crossing generations. Both preserve authored fields and test rejection
  of stale, reused, ambiguous or mismatched inputs.
- StaleLightJobTests and StaleClockPathTests control worker ordering to verify
  that stale work cannot overwrite newer history or bindings. Pause callbacks
  are compiled only for the test executable.
- Historical ReusablePoolTests, LightProviderIndexTests, LightPayloadIndexTests and
  LightSourceHistoryLookupTests cover capacity, collisions, stable storage,
  retirement and reuse.
- FramerateMenuTests covers native 30/60, sorted/deduplicated Windows refresh
  rows filtered by current resolution and grouped from fractional DXGI timings,
  DXGI primary-output selection, rotated desktop dimensions, current-mode mismatch
  rejection and fractional VSync refresh ceilings,
  genuine integer-rate preservation, invalid fractions, dynamic-row Apply/persistence, unavailable
  resolution/enumeration fallback and final Unlimited at 1000 with VSync,
  refresh-based interpolation activation, the 1000 FPS bound, profile
  refresh, staging, preview, Apply/discard and persistence. MenuSettingsTests
  covers legacy DAT upgrades, field preservation, corruption and failed writes, and
  that a save never replaces a DAT it could not read or that a later version wrote.

## Standalone suites

AdvancedGraphicsTests includes its production entry point and runs
AdvancedGraphicsMenuTests, AdvancedGraphicsFirstOpenTests, ShadowMapResolutionTests
and CubemapResolutionTests. Coverage includes Native/2X/4X scaling, shadow
limits, reflection frame consistency, target exclusions, hook rollback,
first-open menu rendering, event isolation, preview, Apply/discard and
independent persistence failures.

SkipIntroTests includes its production entry point and runs BootStateHookTests,
IntroSkipTests and IntroScreenTests. Coverage includes bounded boot lookup,
instance retention, native ABI/exception forwarding, startup movie eligibility,
decoder guards, seek fallback, deferred release, GFx ownership and publication
rollback.

XInputProxyTests exercises the production proxy with simulated loader outcomes
and real InitOnce concurrency. It checks restricted loading, forwarded exports,
ordinal fallback and continued XInput forwarding when optional ASIs fail.

## Build checks and cleanup

BuildCleanupTests.ps1 runs before the C++ suites. It checks intermediate/fixture
removal, preservation of deliverables and unrelated files, standalone cleanup
scope, and repeated cleanup of an already-clean tree.

ArtifactChecksTests.ps1 runs in the proxy build against corrupted copies of the
built DLL. It checks rejection of missing ASLR/DEP, writable/executable sections,
missing version resources, invalid section tables and truncated images.
Production verification also checks exports, artifact privacy and exact
deployment size, timestamp and SHA256.

Successful builds remove regression executables, fixture DLLs and compiler/linker
intermediates. Final plugin/proxy binaries, release manifests and the final
framerate PDB remain. Failed stages retain remaining files for diagnosis.
See the [project README](../README.md) for the full build and cleanup process.

## Reference data and limits

SceneRepeatCapture.h supplies recorded scene data; CapturedEndpointTimingTests
and ScenePresentationViewTests exercise endpoint ordering and history views.
MatrixInterpolationReference.h, PresentationReferenceHelpers.h,
RepeatedSceneLookupReference.h, SingleSceneSlotReference.h and
SceneClockReadReference.h retain comparison implementations used by the suites.
LegacyVehicleAdmission.h supports historical admission comparisons. These
helpers are test-only and are not compiled into the shipped ASI.

Keep reference behavior independent when changing production algorithms.
Regression assertions and synthetic fixtures do not establish measured gameplay
frame times, FPS, 1% lows or resolution of every visual issue.

See the [source map](../source/FramerateUnlocker/README.md) for module ownership
and [project instructions](../AGENTS.md) for build and gameplay-task rules.
## Scaling and incremental effect maintenance

`ScalingPathTests.h` checks stationary retention,
incremental expiry through map rehash/deletion, binding packet conflicts and
separate wheel identities, and capture-local memory protection validation.
`CpuPresentationCohortTests.h` also checks that next-tick candidates survive an
earlier cohort closing before their own CPU publication.

Effect expiry checks are spread across publications. Both 60 unused physics ticks
and one second must elapse before deletion; reclaiming a large backlog can take
additional publications. Active stationary objects remain observed and retained.
Map/group scan budgets are max(256, ceil(population/16)); delivery-slot scans use
max(512, ceil(population/16)). Rehashing, vector compaction and delivery-index
rebuilds can still perform proportional work when storage is actually reclaimed.


## Runtime diagnostic removal

Runtime profiling and the live collector have been removed. Regression harnesses retain native ABI, identity/validity and interpolation coverage without a runtime diagnostics interface.

Historical later-light correction helpers are isolated under reference/light-correction/ and included only through LegacyLightCorrection.h. The fixtures preserve analytic alignment, provider identity/validity, late-consumer and index coverage without production globals or callbacks. PruneReferenceEffectHistories adds historical delivery pruning only in these tests; production PruneEffectHistories handles source/shadow/sun histories exclusively. Native light-source interpolation and generic/native vehicle flare regressions continue to exercise production code.

LegacySceneHelpers.h / LegacySceneEndpoints.h isolate retired endpoint/association behavior. LegacySceneTrackedSlot adds test-only matching stamps to production candidate storage; prediction references derive world positions directly instead of expanding production history entries. Regression comparisons retain selected slots and presented pose checks, while assertions tied only to the removed cache implementation are retired. Flare tests explicitly reject null textures and descriptors whose tail is unreadable despite a readable texture field.
