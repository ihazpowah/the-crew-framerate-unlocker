# The Crew adapter

TheCrew.FramerateUnlocker.cpp composes the production headers into one C++17
translation unit. Implementation headers are not separate translation units.

The adapter composes the portable [interpolator](../interpolator/README.md).
It owns native discovery, validation, synchronization, clocks, conversions and
private delivery. Numeric algorithms and retained history/storage implementations
live in the core; the adapter supplies game-specific policies and pure codecs
for its owned numeric samples. No core operation reads native pointers.

## Module ownership

| Directory | Responsibility |
| --- | --- |
| runtime | Plugin/controller state, FPS enforcement, stage resolution and network-worker repair. |
| hooks | Near allocation and generated x64 callback stubs. |
| clock | Immutable physics-time intervals and render-frame publication. |
| config | Adjacent DAT path and saved FPS selection. |
| menu | FPS choices, preview, Apply and discard. |
| menu/DisplayRefreshRates.h | DXGI display queries shared by menu and runtime through DisplayModes. |
| startup | Feature installation and controller-loop startup. |
| input | Controller map cursor movement, activity detection and conditional height easing. |
| presentation | CPU vehicle, prop, wheel, bone and camera interpolation; ownership discovery; minimap and above-car player tag presentation. |
| presentation/cpu | Ordered CPU state, readability, resource lifetime, pose encoding, binding, capture, delivery and hook implementation headers. |
| presentation/history | Core history aliases, native clock validation and source-light cohort publication. |
| presentation/math | Split-coordinate encoding and padded basis bridges to the portable kernels. |
| presentation/effects | Native vehicle-flare boundary and generic flare projection using the presented CPU camera. |
| presentation/lighting | Native light-source interpolation before the native builder. |
| presentation/shadows | Private CPU-selected shadow-camera inputs and the separate solar-direction timeline. |
| presentation/MinimapHooks.h | Native minimap hook installation. |
| presentation/PlayerTagNative.h | Verified Flash batch layouts, hook signatures and native addresses. |

## Runtime behavior

The FPS menu offers native 30, native 60, unique game-window monitor refresh
rates above 60 and below 1000 supported at the current Windows resolution in
ascending order, then Unlimited, using the existing 1000 FPS cap. DXGI rational
timings are rounded to the nearest whole FPS before deduplication, grouping
119.88/120 and similar fractional variants without changing the display mode.
The game window's monitor selects the DXGI output, desktop mode and available modes;
the current-mode result must match the output's desktop bounds. Rotated outputs
use desktop-oriented dimensions for both the current mode and the mode list.
Unlimited retains that software cap with VSync enabled and leaves
presentation pacing to native VSync. Interpolation activation still uses the
game monitor's refresh ceiling. Native 30/60 and the displayed selection are preserved.
The VSync ceiling follows window moves. Menu rebuilds refresh monitor-specific
choices while pending selections retain their original indices until Apply/discard.
Apply saves the selection in
TheCrew.FramerateUnlocker.dat beside the ASI. Legacy FPS-only DAT files remain
readable. No INI is required. A DAT that another program holds is retried for up to
63 ms; one that stays unreadable, or that a later version wrote, is left as it is: Apply
then does not save and the choice stays staged (shared/MenuSettings.h, also used by
Advanced Graphics).

Controller map cursor movement retains its native 60 Hz response across render
rates and variable frame times, including acceleration and release behavior.
A paired activity fix prevents small high-FPS frame displacements from being
discarded. Mouse input keeps its native path.

When active, cursor world-height easing retains its native 60 Hz response across render
rates. Its fixed 10% step is extended using the render manager's elapsed seconds;
the native activation condition and world-to-screen projection remain in place.

Bezier camera-transition easing and vehicle-whoosh release extend their native
60 Hz coefficients using the native elapsed seconds. Bezier retains its
direction blend/normalization, scalar FOV/clipping updates and duration timer;
whoosh retains its proximity refresh, cutoff and audio parameter delivery.
At a native 60 Hz interval the original float coefficients are used directly.
The paired hooks validate both executable profiles and install together.
`RenderResponseTests` covers their numeric response and executable hook ABI.

Driver/avatar pose smoothing extends both native 0.9/0.1 recurrences using the
elapsed seconds already supplied to the driving component. Native float operation
order, target scales and exact 60 Hz coefficients are preserved. The independent
optional hook validates both executable profiles; `DriverPoseTests` checks its
elapsed-time response and executes the replaced native block to verify its ABI.

World trains advance every render from a whole-millisecond clock read at an uneven
moment in the frame, so they have no tick pair to blend and their steps differ by tens of
percent at high frame rates. A hook on the route-position function returns a steady
position instead, advanced by the elapsed seconds both native callers already hold, with
errors against the native position decaying over about 160 ms. Carriages, physics bodies
and the train's native speed all follow it, within centimetres of the native position. A
first sample, or a jump of over a metre such as a looped route's wrap, restarts from the
native position. Mission trains integrate their own step and are not affected. The
independent optional hook validates both executable profiles; `TrainMotionTests` covers
the resulting speed and calls the stub with elapsed seconds in XMM8.

After a successful dynamic-buffer lock, the game passes the freshly mapped
write-combined range to `IsBadWritePtr`, which reads every page. A live probe
measured seven such calls (7.37 MiB) per frame on the Present thread, all
returning FALSE. A `kernel32` hook returns FALSE for that single return address
only; all other callers reach the original, and no game code changes. The
executable call site is guarded in both executable profiles. An
18-pair in-game A/B measured about 0.045 ms per render frame saved (about 1%).
`MappedWriteProbeTests` checks call-site scoping, native results elsewhere and
retirement.

The in-game measurements below come from one development PC, many of them with other plugins
active that are not part of this release. Results elsewhere will differ.

The main loop runs every game task on every rendered frame, including frames with no new
physics tick, and calls each through a pointer in its list node. `TaskGate` replaces that
pointer for chosen tasks so they run less often, with no game code changed. It uses time
rather than ticks, so a gated task keeps running in menus and pauses. Two tasks are gated:
the display-settings poll, which first checks whether `TheCrew.cfg` exists, a file-system
call, runs every 100 ms; and network socket servicing runs at most every 15 ms, so at 60 FPS
or below it still runs every frame, as native. A task that reads a per-frame time step must
not be gated this way, because it would receive only part of the real time and run in slow
motion. Both executable profiles are supported. `TaskGateTests` checks the average rate,
running every frame at a 60 FPS cap, resuming after a long stop, exact callback matching and
forwarding.

Three more items run less often because their results cannot change every frame. A driving
A/B measured 0.31 ms per frame saved for the three together.
- **Skill zones:** the skill-zone task, 0x4BE0C0, runs only when a new physics tick has
  arrived, by the same node-pointer swap. Rendered frames blend the last two ticks, so without
  a new tick there is no new position to test. While a skill zone is attached it runs every
  frame, and it still runs every 100 ms when physics stops.
- **Network player:** the player's network update, which polls PvP league records, runs at most
  every 33 ms. That matches the game's own native 30 FPS mode.
- **DLC answers:** the add-on ownership and Wild Run checks each run once per owner (the
  manager, so once per session), and every later call returns that real answer. A new owner asks
  the real check again. There is no refresh and no A/B switch; in a test build, bit 5 of the
  status file's installed mask (`AnswerBit`) shows that it installed. An answer that would change
  later in a session, or a first answer given before the game knows the account's entitlements,
  stays until the game restarts. Four call sites are redirected; all four install or none does,
  and each installs only when its guard bytes match and its CALL reaches the check it replaces.
  The fourth is the map and minimap icon code, which asked the ownership question once per icon.
  With a 500 ms refresh, which was used until 2026-11-11, this took the open world map from 181
  to 387 FPS (in-game A/B, measured, 2026-11-10); driving was unchanged. Never refreshing measured
  the same as that refresh at a parked city view (in-game A/B, measured, 2026-11-11).

Each item installs only when its code matches the Ubisoft build or its mapped Steam counterpart.
`TaskGateTests` also checks the skill-zone cadence, the tick slots, the 33 ms interval, that each
answer is asked once per owner and then kept (zero answers and a null owner included), and the
call-site stub encoding.

Gated work stays off the physics tick's own frame. The loop iteration a tick arrives in already
carries the physics step, about 0.33 ms more. While driving, those frames (one in five at about
315 FPS) were 71-84% of the slowest 1%, and the skill-zone task alone added 0.28 ms to them
(measured, 2026-11-10). Each gated task therefore has a slot, the first iteration after a tick in
which it may run: the skill-zone task and interval runs of the countdown (0x4C66A0) take the
first, interval runs of the UI task the second, so the two heavy runs never share a frame. A slot
never reaches past the previous tick period, keeping one iteration in hand for a shorter one; at
lower frame rates the slots narrow, and at or below the tick rate nothing waits. The skill-zone
task still runs once per tick. The input task 0x459C40, input-driven UI frames and an attached
skill zone are unchanged.

In-game A/B tests while driving (2026-11-10, 300 s each, measured): waiting one iteration gave
p99 -0.205 ms against no spread (14 of 14 pairs); the UI task's second slot then gave p99 -0.079
ms more (10 of 14 pairs), with p99.9 unchanged. Also giving the countdown and the 15 ms network
task (0x4164C0) a third slot stacked them there and lost (p99 +0.063 ms, 4 of 15 pairs).

Load budget (`TaskGate.h` `Budget`, A/B bit 25, released 2026-11-13). The slots place gated runs
by the tick alone, but the slowest frames also stack them on other occasional main-thread work. A
frame's main-thread work runs from one render handoff to the next, stamped in
`PublishRenderFrameState`. The skill task, countdown, UI task and network task run just after a
handoff, and the input task just before the next, after TCU's once-a-second task. A due run waits
one iteration when the time since the handoff is already 0.5 ms over that gate's usual time. It
also waits, for at most 10 ms, while the current window is expected to end within 3 ms of a
predicted heavy one: a frame window 0.7 ms over the usual one that repeats 990-1010 ms later sets
that rhythm. Nothing waits at about 80 FPS or below, deep into a long window, on input-driven or
paused UI frames or with a skill zone attached; a skill run waits only within its tick period. A
held run later runs with the steps summed meanwhile, so the work moves rather than disappears.

In-game A/B while driving (2026-11-13, 300 s, measured from 20 s on, both parts together): mean
frame unchanged (-0.005 ms); 0.1% low 247.2 to 271.0 FPS, 1% low 310.6 to 320.9 FPS, pooled p99.9
3.555 to 3.293 ms, frames over 4 ms 17 to 8. Per-window pairs leaned the same way without being
consistent (6-9 of 13 pairs); the user accepted the run without a second one. In a test build the
status file's `budget` line counts the frame windows, waits, forced runs and the rhythm.

Store service update (`TaskGate.h` `Elapsed`, A/B bit 27, released 2026-11-14). The
services' update list (manager +0x268) holds SvcNetwork, SvcPresence, SvcOSK, SvcProfanityFilter,
SvcCommunityFeed, SvcTag, SvcMarketplace, SvcAI (the input task 0x459C40) and SvcPlayer. The store
service's update 0x343670 is a jump into protected code. In every capture it cost 0.031-0.037 ms per
frame, with or without a tick, and the list runner ignores its result (measured, sampled). It runs
as a time-step task: at most every 15 ms on slot 1, with the steps summed since its last run in case
it reads the clock's getter. It runs as native while a menu, a pause or the map may be showing
(`shared/MenuActivity.h`, which also counts a missing or stale signal as a menu). The Steam build
maps it to 0x341290 with its own stub bytes. In-game A/B tests while driving (2026-11-14, 300 s
each, measured from 20 s on, 10 s windows):

| Scene | FPS | Mean frame, off to on | Saved | Pairs on faster | Paired p99 saved |
| --- | ---: | --- | --- | ---: | --- |
| City | about 400 | 2.508 to 2.504 ms | -0.002 +/- 0.011 ms | 7 of 14 | not consistent |
| Rural | about 636 | 1.572 to 1.566 ms | +0.0056 +/- 0.0023 ms | 11 of 13 | +0.039 +/- 0.015 ms (10 of 13) |

In the city run the GPU was busy 81% of the frame and the saving did not reach frame time. The gate
skipped 85-91% of the calls and never ran for a menu while driving. A visible mouse cursor counts as
a menu screen, which keeps this gate and the UI gate native. Released on 2026-11-14. In a test build
the status file line `marketplace` counts native, skipped, interval and menu calls.

Shader permutation lookup: the render thread looks up a shader permutation for every render
record, about 6,000 to 11,000 times per frame, by binary search over one sorted array. A small
table, indexed by the record's flags, remembers where each key was found and the entry's object,
so its reads can start before the key is known. A remembered position is
used only while the array still holds that key there with a smaller key before it, which is the
position the game's search returns. Entries that still need creating or loading go through the
game's function. It installs only when the whole function and its key function match the Ubisoft
build byte for byte. An A/B at a night city view, where the render side limits, measured 0.051 ms
per frame saved (FPS 247.9 to 251.3); while driving at 345 FPS it made no difference.
`TaskGateTests` compares it with `std::lower_bound` on large, shifting and duplicate-key arrays,
and runs it call by call against a model of the game's function.

Batch-build entry sort (`runtime/BatchBuild.h`): the render workers' batch build,
`CClusterRendererBatchBuildJob`, sorts each cluster's 16-byte draw entries with the CRT `qsort`
and one of two game comparators, about 1,000 small sorts per frame in a city. The render thread
waits for this job. A hook on `MSVCR110!qsort`, which the game reaches through its protector's
import thunk, sorts those entries itself with a port of the VC11 CRT algorithm and the comparator
inlined. Every comparison and swap is the same, so the order is the same, ties included, and every
other `qsort` call goes to the CRT. It installs only when both comparators match the Ubisoft build
byte for byte. In-game A/B while driving in a heavy city area (2026-11-11, 300 s, measured): mean
frame 3.055 to 2.983 ms (on faster in 13 of 15 pairs), p99 -0.086 ms and p99.9 -0.198 ms (14 of 15),
327 to 335 FPS; at a lighter spot the mean gained only 0.012 ms. `BatchBuildTests` compares the
port with the real `MSVCR110!qsort` driven by the game's comparator code on tied, wrapping-group
and NaN-distance entries, checks the detour's filter and installs it into a stand-in image. A
cache for the job's instance decode was also built and tried. It hit 99.99% of the time but made
average frames 0.071 ms slower, so it was removed.

Render-target hazard check without reference counts (`runtime/ViewResource.h`, A/B bit 20): while the
render workers replay draw records, the game's binding commit (0x1639540) asks
every bound target view, the depth view and up to 18 pixel-shader views for their resources
whenever targets or shader views change, compares, and releases each one: 0.036-0.049 ms per worker
per frame of reference-count traffic (sampled, 2026-11-11). Its three `GetResource` calls go to a
per-worker cache and its three `Release` calls are skipped. A view's resource never changes, and a
cached answer only lives until any view is created (creation hooks on the device end the epoch), so
the pointers, comparisons and unbinds are the game's, and every count ends where it would have.
`ViewResourceTests` runs the game's own block (copied from the Ubisoft build) native and patched on
2,000 random binding states and requires identical state bytes and reference counts. In-game A/B
while driving in a heavy city area (2026-11-11, about 220 FPS, 300 s, measured from 20 s
on, 13 pairs): mean frame -0.028 +/- 0.006 ms (12 of 13 pairs), p99 -0.072 +/- 0.029 ms, p99.9 within
noise; 96% of lookups came from the cache. Released on 2026-11-11.

Cluster-consume records without dead initialisation (`runtime/RecordInit.h`, A/B bit 22): on the
render thread, after the batch-build join, 0x16EAC90 allocates a 0xB8-byte render record per mesh
part (0x165A5B0, called at 0x16EAE71) and copies the part's 0xB8-byte template over all of it. The
allocator's header writes and its `memset` of 0x88 bytes through the protector's import stub are all
overwritten. That call site gets its record from the allocator's own bump arithmetic, uninitialised,
with refills left to the game. The record and cursor are the game's, so after the copy memory is byte
for byte the same. It installs only when the call site, both copy paths and the allocator match the
Ubisoft build. `RecordInitTests` runs the game's own allocator code against the skip on 5,000 random
allocator states. In-game A/B while driving in the worst-case city area (2026-11-11, 300 s,
measured from 20 s on, 13 pairs): mean frame 4.413 to 4.224 ms (-0.190 +/- 0.003 ms, on faster in all
13 pairs), p99 -0.268 +/- 0.028 ms (13 of 13), p99.9 within noise, 226.6 to 236.4 FPS. About 8,400
records per frame skip their initialisation there. Released on 2026-11-11.

Cluster-consume batch build on the idle job pool (`runtime/JobPools.h`, A/B bit 28): the game has two
job pools of four workers. Each works through its pushed job sets one at a time, in order. At night the
street-light update (0x171A890) pushes its grid, vertex, edge and cluster jobs to pool 0 just before the
cluster consume pushes its batch build (CALL at 0x16EA939) to the same pool. The render thread's consume
join therefore waited behind the street lights: 0.731 ms per frame on the worst-case city route, while
pool 1's workers were idle 94-100% (sampled). At that CALL the plugin moves the batch-build set to pool
1 (the set's pool field, +0x68) while a job chain, a set with barriers like the street lights', is
waiting or running on pool 0 and pool 1 has no work, and back to pool 0 otherwise. The jobs are the
same; the game already runs batch-build jobs on pool 1 for some sets. A set moves only when it is idle
and the pool it leaves no longer holds it, and never when it has fewer per-worker events than pool 1
has workers. A set the game made for pool 1 is left alone, including one it makes again at a known
address. It installs only when the call site, the submit, the job-set constructor, the next-set
function and the push match the Ubisoft build. `JobPoolsTests` runs the game's site and submit through
the installed hook.

In-game A/B at night, first version (moved whenever pool 0 was busy), 2026-11-14, 300 s
each, measured from 20 s on, 13 pairs:
- worst-case city spot: mean frame 4.738 to 4.540 ms (-0.197 +/- 0.008 ms, on faster in all 13
  pairs), p99 -0.164 +/- 0.032 ms (11 of 13), 211.1 to 220.3 FPS;
- a lighter spot: -0.080 +/- 0.005 ms (13 of 13), p99 -0.044 ms (10 of 13);
- p99.9 within noise at both.

By day that version also moved about 0.8 sets per frame and made p99 0.158 +/- 0.035 ms worse (on
better in 3 of 14 pairs, 315 FPS, mean unchanged), because pool 1 also runs visibility and main-thread
jobs. By day pool 0 was mostly busy with 2-item sets, not a chain. Hence the chain test.

The released version (chain test), same method:
- worst-case night city spot (14 pairs): mean frame 4.843 to 4.570 ms (-0.273 +/- 0.009 ms, on faster
  in all 14 pairs), p99 -0.227 +/- 0.016 ms (14 of 14), p99.9 -0.409 +/- 0.167 ms (11 of 14), 206.5 to
  218.8 FPS;
- daylight spot (13 pairs, 311 FPS): mean -0.003 +/- 0.003 ms, p99 +0.004 +/- 0.004 ms, both noise.

Released on 2026-11-14.

Replay jobs started longest first (A/B bit 29) were also built and tried (2026-11-14). The push
(0x1692D20) reordered the job set by each job's time last frame; every item kept its job and so its
command-list slot. The first A/Bs gained about 0.2 ms at p99, but the final ones did not: daytime city
mean -0.013 ms with p99 flat, night city mean +0.010 ms and p99 +0.044 ms (6/14). It was removed.

More job-pool workers were tried again and removed (2026-11-14). Both pools read `JOB_THREADS`
(Clamp(cores - 1, 0, 4)) back to back in their constructor (0x1605FD0), so only both can be raised.
The test raised the settings entry's Max in the heap before the pools read it. Hooking the lookup
crashed the game inside the protector. Separate launches at a night city spot, measured:
- 4 (native): mean 3.711 ms, p99 4.450, p99.9 4.803, 269.5 FPS;
- 6: mean +0.110 ms, p99 +0.092, p99.9 +0.15;
- 8: mean +0.166 ms, p99 +0.23, p99.9 +0.96, ten times as many frames over 5 ms.
The idle-pool routing (bit 28) already uses the second pool's workers.

Constant-buffer field copies without the protector's memcpy stub (`runtime/FieldCopy.h`, A/B bit 31,
released 2026-11-14):
- **The cost:** between the two phases of each render command, the renderer flushes its dirty constant
  buffers. The uploader 0x163D370 maps each one with WRITE_DISCARD and copies its layout fields with
  `call 0xF96082` at 0x163D412, about 2,000-2,500 times a frame. That stub is the protector's memcpy
  import, in mutated code with locked `xchg [rsp]` moves.
- **Profiled** (2026-11-14, night city spot): 0.163 ms per frame on the render thread. During
  55% of the flush no busy-pool worker runs a job.
- **The change:** that CALL goes to `Copy`, a plain memcpy for non-overlapping ranges. Overlapping
  ranges, which an upload never has, still go to the stub.
- **When it installs:** only when the uploader after its first five bytes (another plugin may hook its
  entry), the stub's first six bytes and the CALL's target match the Ubisoft build.
- **Measured in game** (A/B, 300 s each):
  - parked at night: mean -0.061 ms (12 of 12 pairs), p99 -0.096 ms, 236.3 to 239.8 FPS;
  - driving in the city: mean -0.032 ms (12 of 13), 345.8 to 349.4 FPS.
- **Status:** a test build also copies every 256th field with the stub into scratch and compares it
  with the source. Its `field copy` status line has the install step, the counts and the mismatches.
  The A/B runs made 2,260,166 comparisons with 0 mismatches.

A hash index for the consume's batch-constant find-or-create (0x16E9030) was also built and tried
(2026-11-12). It was exact, but the game's per-frame array stays at about 70-100 values, where the
linear search is already cheap: an in-game A/B gave -0.003 ms per frame. It was removed.

Two tasks that read the game's per-frame time step, 0x459C40 and 0x4C66A0, run at most every
15 ms and see the real time that passed since their last run. A gate adds up the clock's step
every frame; a hook on the clock's getter returns that sum only to this clock, on the calling
thread, while the gated task runs. Every other reader gets the real step. A driving A/B measured
0.11 ms per frame saved, and menus, the map and controls behaved as usual. `TaskGateTests`
checks the summed step, the restored step after a run and the owner check.

The UI task 0x2CB180 feeds input to the game's Scaleform movies, then advances them and runs the
HUD. It runs at most every 15 ms in the same way, with two additions. Menu movies read a second
clock that keeps running while the game is paused, so both clocks are summed. Input lasts one
frame, so the task also runs as native on any frame that carries input:
- a frame where the task's own input pass would give a movie an event: a bound press or release,
  a held stick direction, a mouse event for a movie with a cursor, or a movie that takes text;
- a frame where any input state is set for a press or a release, because game code in the task
  reads states directly for tab switching, opening the pause menu and some confirms;
- the whole time the world map is open, because its cursor movement is worked out every frame
  outside the task and applied by it. The map cursor hook names the map to check.

It also runs as native while the game clock is stopped. Reading is exception-contained: anything
unreadable runs the task as native, and after a fault it stops reading for a second. It installs
only when the copied game code matches and the map cursor hook is installed. A driving A/B
measured 0.165 ms per frame saved, FPS 320.7 to 337.2; menus, presses and the map behaved as
usual. `TaskGateTests` checks each input condition against a fake movie, input tree and map, both
clock sums, the native frames and the fault pause.

Each frame the gate reads, it publishes whether a menu, a pause or the world map may be showing
(`shared/MenuActivity.h`, a small per-process block). Pauses, movie input, the open map and
unreadable state count; input edges alone do not, since driving makes them. Another plugin can
skip its menu work while the block is fresh and has shown no menu for 2 s; a missing or stale
block reads as a menu. `TaskGateTests` checks what each frame publishes.

CPU interpolation must install successfully before presentation becomes active.
Startup owns that activation. Shadow, flare, minimap, cursor, menu and light hooks are
optional; a rejected optional target does not stop the core controller loop.
Capture follows the native producer join and validates ownership, native resource
identities, current page protections and the fixed-step clock. Render consumers
receive private frame-owned copies only at verified synchronous consumption
boundaries. Native resource data remains unchanged. The game's resource read
(0x17378B0) has 369 direct callers; only its seven audited synchronous copies may
receive frame-owned memory, so only those seven CALLs are redirected, each through
a stub to its own site helper. The read itself stays unhooked, so every other
caller runs native code with no plugin overhead (offline: 1.9 ns saved per such
call, about 0.09 ms per frame of sampled render-thread overhead at a city view).

The main-view camera builder can run on the producer thread after publication,
before the renderer thread latches its snapshot. That early build uses the
current published CPU camera after generation, epoch, owner, resource-table and
native-pose checks. Later renderer builds retain their latched snapshot. Both
receive private packet copies, keeping cockpit characters and the view on the
same presentation timeline without changing the native camera resource.
Presented cameras store the nearest float world position in high XYZ and only
the rounding residual in low XYZ. The native frustum builder reads high XYZ
alone; retaining the native high position would leave visibility behind nearby
interpolated geometry. The complete position, rotation and opaque W lanes remain
preserved, with native clipping distances unchanged.

Skinned render packets retain their individual bone palettes when outfit or
POV parts share a world transform. Capture observes that transform once per
publication, avoiding duplicate history updates and discarded skin packets.

Ownership traversal caches replay every dependency during each lifetime-locked
capture. Readability certificates remain local to that capture. Page queries
use bounded batches, with metadata fallback for cold pages; batch sizes and
index thresholds do not limit object admission.

All supported objects remain eligible for interpolation. Active stationary
objects refresh observation age. Capture touches each transform so the native
change list refreshes it on the render thread, except a still transform that
was presented at the same native bytes in the two previous captures: it is read
without a touch, so its unchanged model is not uploaded again (A/B bit 13). Inactive histories expire after both 60 unused
physics ticks and one second, with incremental maintenance and storage
compaction. Confirmed retirement can release histories earlier. Snapshot caps
and identity, finite-data and native-layout guards remain intact.

CPU publication closes native light-source cohorts independently of captured
mesh count. Native light sources interpolate before construction; the game owns
later light derivation, serialization, dirty scheduling and buffer delivery.
There is no later CPU light-correction stage and no D3D interception.

The shadow-builder hook uses the selected CPU camera and lets native code derive
cascades, snapping and receiver data. Solar direction uses its own held-producer
timeline. There is no separate production shadow-camera cohort history.

Struck parked and wrecked cars, road signs and speed cameras are concrete rigid-body
types sharing the prop lifetime and delivery path. Their destructors, and those of
standalone characters, all tail-call the shared actor destructor. Its hook removes the
admission before components are deleted; derived cleanup only touches fields that capture
never reads. Keyframed life-event bodies use another physics mode and stay native.

Standalone characters (pedestrians, unattached scene characters) join the capture
through their physics-character callback. Their root advances
once per physics tick while native skinning advances at render cadence, so only the
root transform interpolates; palettes stay native. A root that moves within one
physics tick, as animation-driven motion does, is delivered native until one full
tick passes without such motion. Attached drivers stay with their vehicle.

The navigation ribbon rebuilds its mesh at render cadence with keys that slide along
the route, but its first spline key follows the anchor vehicle's physics endpoint.
Capture copies the mesh after the producer join and moves that key's contribution
onto the presented vehicle, using the native Kochanek-Bartels weights over the first
two spline segments. The render reader receives a private resource and vertex copy;
far vertices must still match the native mesh byte for byte. The correction follows the
vehicle nearest the first key. Hidden meshes, unsupported shapes, stationary anchors and
ribbons with no vehicle there keep native placement.

Vehicle flares pass directly to the native builder within their verified vehicle
call boundary. Generic flare anchors project through the presented CPU camera,
including their camera-dependent depth threshold. There is no flare history
interpolation. Minimap presentation has an independent native pose history.

Active tyre-particle emitters follow the matching wheel's presented translation.
Native wheel indices establish ownership, and tyre/rim variants must agree.
Late attachment updates are rebased through the live particle actor. Previous
delivery offsets preserve native displacement compensation; delay timers and
local-space simulation keep their native inputs.

Released emitters retain their own consecutive, identity-checked motion history,
warmed while active. The handoff preserves placement and displacement continuity,
including skipped simulation callbacks, cleared asset keys and absent wheels.
Detached stationary emitters remain stationary. Removed references, relocated
queues, recycled identities and history gaps reject stale delivery.

After emitter ownership is collected, joined CPU capture retains world-space
particle positions by exact ID in the immutable presentation snapshot. Native
particle integration already advances at render cadence, so these positions do
not receive a second physics interpolation. Capture preserves base/offset pairs
in double precision for small motion at large coordinates. Workers translate
all four native quad corners to the captured position, preserving billboard
shape, spin, color, UV animation and native camera constants/render matrices.
Newborn or reused IDs, ambiguous ownership, malformed records, foreign callers
and missing snapshots fall back to native positions. Per-job snapshot ownership
and exception-safe scope restoration keep nested workers independent.

The global frame lifecycle captures managed producer bindings at native particle
dispatch, after queue handoffs/compaction and before workers are queued. It uses
the exact current render generation, epoch and published physics interval;
consumers require the exact current queue slot and identity. Producer inputs
expire at native join and on reset. Pose capture, interpolation and light cohort
finalization remain at the joined publication boundary. Missing, old, future or
clock-mismatched inputs are rejected without borrowing an older generation.

Tyre/surface smoke and spray consume the global producer-input phase in their
synchronous movement operator: a private state
descriptor clears only emitter displacement for existing world-space particles.
Native velocity, wind, collision, age/size curves and pointed-to particle/mesh
outputs are preserved. Birth operators retain the original displacement for
spawn sweeps. Current active/released effect ownership and exact operator/state
bindings gate delivery, including body spray; NOS and local-space states are
excluded.
Coverage includes wheel/surface queue types 1–5 and body spray type 7, including
the type-5 lingering cloud's age-dependent emitter-follow curve. Type 6 retains
native simulation.

NOS and ordinary exhaust flames use ownership from the native NitroFX hierarchy
and managed particle references. World-space emission receives a private emitter
input that maps the live exhaust point onto the presented attachment. Local-space
simulation stays native; its synchronous render job receives a private emitter
matrix that maps both position and orientation onto that same attachment.
Nested jobs and exception unwinding restore the previous private input scope.
Activation, simulation operators and flame timing remain native.

World-space NOS particles with a native constant unit movement-compensation
curve follow their simulation emitter even after emission stops. Their final
sprite vertices receive the remaining displacement from that simulation origin
to the current presented exhaust attachment. This avoids a speed-dependent gap
during fade-out without applying the emission correction twice. Partial,
age-dependent and detached world-space trails retain native placement. Delivery
requires the current owned emitter, matching particle buffer/count and exact
native sprite-writer caller; positions remain private to the synchronous call.

Named exhaust mounts have their own model-relative history on the shared frame
clock. Capture resolves the mount through its binding actor into native world
space, then removes the selected render model's native basis and pivot. Delivery
composes the interpolated mount with the presented model and preserves the
emitter's authored offset from the live particle actor. This follows a hanging
or swinging bumper without applying its part transform twice. Missing mount
data retains body-only placement; invalidated captured mounts retain native
inputs. Histories keep only consecutive capture cohorts and reset on identity,
source, frame-gap, epoch or physics-step changes.

Capture requires body variants to agree at the exhaust point's float precision,
bounded to one centimetre. Delivery uses the selected transform and live native
attachment, allowing late attachment publication while preserving submesh
offsets. Reparenting, removed references, conflicting variants and stale frames
fall back to native inputs.

Both exhaust coordinate modes receive a private copy of job constants with the
presented camera position and origin when their native values match the captured
main camera. This aligns culling and camera-relative vertices with the car.
Other constants and unrelated views remain native. World-space particles keep
their native render matrices and detached trajectories.

Above-car player tags retain their native Flash layout, visibility, billboard
basis, scale and lift. The Flash worker associates each owned batch with its
vehicle binding; the final draw builder receives a private position correction
from the same render snapshot as the car. Ambiguous shared batches and invalid
or retired bindings fall back to native inputs. Optional null pose fields are
valid in the supported binding mode.

Vehicle-bound holographic dashboards use the same private Flash draw boundary.
Verified binding ancestry associates them with their vehicle through body/dummy
attachments. Their complete world pose is rebased from the worker's native
vehicle pose to the render snapshot, preserving local panel rotation, scale and
glyph offsets. Native Flash batches are never rewritten. Movie admission checks
the Cocoon component and its actor once, then selects billboard or panel delivery.
The motorcycle dashboard attaches through mecha and body actors to the bike;
each reciprocal binding requires bits 0 and 1, with bit 2 optional. Invalid
ancestry or a nonfinite/degenerate corrected pose falls back to native input.

Clocks use frame generation for render identity, physics tick for simulation identity, and seconds for interval fields. Resource generations, capture IDs and reset epochs remain distinct. Native handles and generated callback offsets preserve their layouts.

The render clock retains its live physics/generation fields at their existing
ABI offsets. Retired data slots remain reserved holes. Legacy player-root capture,
write-only frame stamps, render-active counters and the forwarding-only wheel
writer hook are absent. The wheel resolver caller guard remains active.

## Shared code and tests

Shared code provides native GFx layouts, menu ABI declarations, safe memory
access, coordinated hook chaining and DAT storage. Mutable plugin state remains
independent of AdvancedGraphics, SkipIntro and the XInput proxy.

Historical GPU association, player-root admission, endpoint reconstruction,
shadow-camera fallback, pooled storage and later light-correction implementations
live in tests. They are not included by the shipped ASI. Runtime diagnostics and
benchmark controls are absent; saved captures remain historical evidence.

Run build/build-scripts/build_TheCrew.FramerateUnlocker.bat from the project root.
The canonical build runs independent portable checks and the six regression suites, builds the companion ASIs
and proxy, validates and deploys the exact artifacts, and cleans intermediates.
Preserve native ABI layouts, hook signatures and presentation timing when editing.
Passing regressions does not establish that every gameplay visual issue is resolved.

See the project README, AGENTS.md and tests/README.md for the build workflow and
regression coverage. Historical light-correction fixtures remain under
tests/reference/light-correction.

See [architecture](../../docs/Architecture.md) for CPU composition and test boundaries.

Manual shift commands are retained between render input copies and delivered once
to the next native physics gearbox update above 60 FPS. The native gearbox keeps
its clutch, cooldown and shift acceptance rules. Direct H-shifter inputs and native
30/60 FPS behavior remain native. Pending commands expire after 250 ms and reset
when the vehicle, input source, thread or presentation epoch changes.
