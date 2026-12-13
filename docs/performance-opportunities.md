# Performance opportunities and profiling data

`performance.md` says how to measure the server and records the Raspberry Pi
campaign of November 2026. This document collects what symbol-level profiles
on other hosts have found since, ranks the opportunities they expose, and
holds the questions still open, so that the next round of work starts from
evidence rather than from memory. Add to it as data from more hosts arrives;
a decision taken here names the data it rests on.

## The x86-64 profile (December 2026)

Two sessions on the same machine, an Intel Core i9-12900 (8 P-cores, 8
E-cores, up to 5 GHz) running Debian 13 (kernel 6.12, glibc 2.41), headless,
no client attached, the server pinned to the P-cores. The cpufreq governor
was `powersave` and was not changed.

- 2026-12-10: the shipped `beebium-server-0.25.3-linux-amd64` bundle, which
  is stripped (`CPACK_STRIP_FILES`), so `perf` gave shared-object shares only.
- 2026-12-11: v0.26.0 built on the machine with vcpkg at the manifest
  baseline, `x64-linux-static`, `-O3 -g -fno-omit-frame-pointer`. The frame
  pointers cost 3 to 6% of ceiling against the stripped bundle (about 4% on
  average), the usual price of giving up a register on x86-64, so the
  percentages below slightly over-weight small call-heavy functions against
  big inlined ones. The ranking is sound.

Scenarios are those of `tools/perf/profile_server.py` (idle MODE 7 prompt,
`mode2` drawing loop, `disc`, `tube`) plus three added for the occasion:
`sound` (all four SN76489 channels sounding at the prompt, the signature of
#342), `master-disc` (the Master's built-in 1770 DFS, `*DISC` first) and
`master-tube` (the Master with a coprocessor). Speed 10 for the ceilings, 15
to 20 s windows; one run per scenario on the second day, two on the first,
which put the run-to-run spread at about 2%.

### Ceilings at 10x

| Scenario | Stripped -O3 bundle (v0.25.3) | Frame-pointer build (v0.26.0) |
|---|---|---|
| Model B idle | 7.83x | 7.50x |
| Model B mode2 | 7.52x | 7.31x |
| Model B disc | 7.54x | - |
| Model B sound | 7.55x | 7.11x |
| Model B tube (65C02, 3 MHz) | 5.71x | 5.49x |
| Master 128 idle | 7.64x | 7.31x |
| Master 128 mode2 | 7.02x | 6.66x |
| Master 128 master-disc | 7.17x | - |
| Master 128 master-tube | 5.45x (65C02) | 4.96x (65C102, 4 MHz) |

Every scenario holds 1.000x at speed 1. The emulation thread is
compute-bound: IPC 3.2 to 3.6 on the P-cores, cache misses negligible. Per
emulated 2 MHz cycle the process executes about 1,190 host instructions on
the Model B idle (1,210 in MODE 2) and 1,310 on the Master idle (1,370 in
MODE 2), the render thread's 8% included.

The server's own ceiling estimate at speed 1 is about three times too low on
this machine: under `powersave` the core runs at about 1.5 GHz when the
server needs a sixth of it, and at 4.9 GHz at 10x. The estimate assumes the
clock it was measured at. This is worth a note in `performance.md`'s
description of the three numbers.

### Where the time goes

Self time as a percentage of all samples, grouped by symbol name. The
emulation thread holds 91 to 94% of samples, the render loop 6 to 8%, the
pacing timer 0.3%, every other thread under 0.05%. Rows sum to about 88%
because symbols under 0.2% are dropped.

| Subsystem (self) | B idle | B mode2 | B sound | B tube | M idle | M mode2 | M tube |
|---|---|---|---|---|---|---|---|
| video (CRTC tick, ULA, `VideoRenderer::render`/`deliver`, SAA5050) | 27.8 | 29.3 | 27.7 | 21.6 | 26.3 | 28.7 | 18.2 |
| both VIAs and their peripherals, polled both edges every cycle | 19.6 | 18.3 | 18.6 | 14.9 | 18.4 | 17.3 | 12.9 |
| step loop (`step_cycle`, `execute_cycle`, `run`) | 16.4 | 17.5 | 15.5 | 12.3 | 17.2 | 17.8 | 12.3 |
| sound (SN76489 tick and anti-alias filter) | 8.3 | 6.3 | 11.1 | 6.1 | 8.1 | 5.9 | 5.2 |
| serial ULA, cassette, ACIA (nothing attached) | 5.9 | 5.5 | 5.6 | 4.1 | 3.7 | 3.2 | 2.6 |
| memory dispatch (`dispatch_read<N>` chain, `Master128Hardware::read`) | 4.6 | 5.0 | 4.3 | 4.1 | 8.7 | 9.7 | 6.7 |
| IRQ fold (`fold_irqs`, five sources polled per cycle) | 3.6 | 3.9 | 3.4 | 3.0 | 3.7 | 3.6 | 3.5 |
| 6502 core (the C library) | 2.0 | 1.6 | 2.0 | 1.2 | 1.1 | 1.4 | 1.2 |
| Tube and coprocessor plugin | - | - | - | 20.9 | - | - | 25.7 |
| disc controller tick (1770 fitted, no disc) | - | - | - | 0.7 | 0.6 | 0.9 | 0.5 |
| render-loop thread (`FrameRenderer::process_unit`) | 8.3 | 7.5 | 7.9 | 6.3 | 8.4 | 7.0 | 5.7 |
| pacing-timer thread | 0.3 | 0.3 | 0.3 | 0.3 | 0.3 | 0.3 | 0.3 |

The headline: the 6502 core is 1 to 2% of the time. Everything else is the
machine around it, and almost all of that is flat per-cycle work that runs
whether or not anything changed. gRPC, protobuf and abseil do not appear
(no client), and no pacing or clock symbol reaches 0.2% at 10x.

### The hottest lines

From `perf report --sort sym,srcline` on the emulation thread (Model B idle;
header-inlined code resolved to lines, `.cpp`-compiled bodies such as
`Via6522.cpp` and `Sn76489.cpp` only to offsets):

| % | Where | What |
|---|---|---|
| 2.84 | `VideoRenderer::deliver`, `VideoRenderer.hpp` | the 16-byte copy of a `PixelBatch` into the next ring slot |
| 2.83 | `VideoRenderer::render`, `PixelBatch.hpp` `set_char_scanlines` | read-modify-write of two 4-bit fields inside pixel words that were just stored |
| 1.46 | `fold_irqs` | the five-source IRQ poll |
| 1.26 | `dispatch_read<6>` | the System VIA level of the region walk, through which RAM reads also pass |
| 0.93 | `VideoRenderer::render`, `Saa5050.hpp` `blend()` | gamma blend lookups per half-character |
| 0.77 | `Machine::step_cycle` | `++cycle_count; ++unpublished_steps_` |
| 0.76 | `Machine::step_cycle`, `TypeAheadQueue::tick` | two relaxed atomic loads per cycle |

With `set_type` and `set_flags` the batch metadata written as partial
stores into pixel words, plus the per-batch copy, is about 7% of all samples
on an idle screen: the two hottest lines in the profile. `step_cycle`'s own
10% is a long list of per-cycle tests each under 1%: the type-ahead atomics,
the empty Tube socket's time store, the Econet NMI level with no Econet, the
IRQ level compare, the stretch test, the counters.

### The Tube

Model B `tube` (65C02 at 3 MHz, a BASIC loop on the second processor). The
coprocessor costs 21.9% inclusive (`CoprocessorRunner::run_until`), the gap
between 7.5x and 5.5x, but only about 7.5% of that is the 65C02 itself
(`CoprocessorCpu::tick` with the M6502 step inlined, plus the C library's
cycle functions). The rest is fixed cost per invocation:

| Part | Share of all samples |
|---|---|
| the per-cycle budget loop (`run_until` self, `execute_one_cycle` self: crystal-tick budget, `cycles_due`, refresh timer, `++sequence_`) | 6.1 |
| IRQ and NMI level pushed into the CPU every coprocessor cycle (`M6502_SetDeviceIRQ/NMI` through the PLT, the `TubeUla` thunks); the host tells its CPU only on a change | 3.5 |
| `check_breakpoints` and `check_watchpoints` called per cycle with nothing set | 3.3 (3.8 with PLT stubs) |
| PLT stubs: every hot call inside the plugin and into the 6502 library is an exported symbol (no `-fvisibility=hidden`, no `-Bsymbolic`, no LTO in the plugin) | 2.5 self, 4.3 inclusive |
| Tube register traffic proper (`TubeUla::host_read`, `update_interrupts`) | about 1 |

How the coprocessor is driven matters as much as what it costs: 92% of
`run_until` calls come from `TubeSocket::read()` syncing the coprocessor
before a host register read, under 0.2% from the batched `host_cycle()` path
meant to run it every 8 host cycles. The host sits in the Tube idle loop
polling the status registers, so the coprocessor runs in slivers of about one
of its cycles per host register read, each sliver paying the whole fixed
cost. The Master's 65C102 (4 MHz) is the same picture scaled by 4/3.

### The Master against the Model B

The Master executes about 10% more host instructions per emulated cycle
idle, 13% in MODE 2. About half of the gap is `Master128Hardware::read` (2.4
to 3.0%): the ROMSEL/ACCCON paging decision taken on every CPU read before
the region dispatch. The other half is the longer region walk the Master's
finer SHEILA map forces on every access: 22 regions to the B's 16 (SHEILA is
cut into 4-byte regions at &FE20 to &FE3C), RAM at index 19 rather than 13,
five non-inlined call levels rather than four. Smaller items: the Master's
System VIA peripheral wraps the B's, two virtual layers per cycle (+1); the
two Tube sockets and the 1770 tick in `step_cycle` (+1); and in MODE 2 the
stale data bus means `VideoBinding::tick_falling` is told of every fetch.

### MODE 2 against MODE 7

On the Model B the video side of the emulation thread rises from 27.8% to
29.3%: the SAA5050 decode disappears and the ULA's per-cycle work takes its
place (`tick_falling` self nearly doubles, `emit_2_pixels_4bpp` appears).
The render-loop thread gets cheaper (6.8% to 5.1%): teletext half-character
batches are more work for `process_unit` than bitmap batches. Video costs
more than the CPU side (step loop, 6502 core, memory dispatch: 23 to 24%) in
both states. The CRTC's `Output` struct is built and copied every tick, the
renderer is entered every tick whether or not a character is due, and the
teletext end-of-line bookkeeping still runs in a bitmap mode.

### Wake-ups at speed 1

Idle Model B, no client, 10 s windows, from `perf stat --per-thread`, the
per-task switch counters, sampled `/proc/<tid>/syscall` and context-switch
stacks (tracepoints need root):

| Thread | switches/s at 1x | switches/s at 10x | blocked in |
|---|---|---|---|
| `pacing-timer` | 4,861 | 4,895 | `clock_nanosleep` |
| emulation (main) | 4,862 | 2.3 | `futex` (the tick condition variable) |
| `render-loop` | 5,029 | 4,979 | `clock_nanosleep` |
| all gRPC, `event_engine`, indicators, other | about 60 | about 60 | `futex`, `epoll_wait` |
| total | 14,750 | 9,900 | |

So the switch rate at 1x is the pacing slice and the render loop's poll in
near-equal halves. It is not the audio ring (no consumer without a client),
not the gRPC streams, not the heartbeat. With a client attached the frame
stream, audio stream and heartbeat add their own, not measured here.

What one pacing tick is: `PacingClock::timer_loop` sleeps the measured sleep
quantum (`measure_sleep_quantum` reported 152 us on this machine) and
signals the emulation thread, which runs the cycles the deficit controller
owes for the wall time elapsed and parks again. The tick lands at 205 us,
not 152, because Linux's default 50 us timer slack is added to a nanosleep
of that length (the quantum measurement sleeps 100 us and sees 152; the loop
sleeps 152 and sees about 205). The controller hands out cycles by elapsed
time, so this costs no speed, only coarser ticks: one slice at 1x is about
410 emulated cycles. `PacingConfig.pacing_hz` (200 in every hardware policy,
nominally 10,000 cycles a tick) is not read by the timer loop. At 10x the
emulation thread never blocks (`tick_ready_` is already set when it looks)
while the timer keeps ticking at 4.9 kHz for bookkeeping alone.

## The pacing question (decided 2026-12-12: a calibrated target tick of about 1 ms)

The quantum-based pacing came in on 2026-04-04 ("Rewrite pacing with
adaptive sleep quantum and deficit controller"), replacing the fixed 200 Hz,
10,000-cycles-a-tick scheme with "run N cycles, then one minimum-length OS
sleep", N from the deficit controller. Its stated goals were smooth pacing
and catch-up without racing, measured in OSBYTE calls a second. The commit
also made the timer "optionally interruptible by io_pending for Tube
latency": at the time the coprocessors were separate processes talking
through shared memory, which were removed three days later. The `io_pending`
hook is still in `PacingClock.hpp` with no caller.

The reason that still stands for a short slice is latency of stimuli from
outside the emulated system that cannot be paced with it: Econet traffic,
pointer input, bytes on a real serial port. Those arrive on host threads and
are buffered until the emulation thread next runs a slice, so the slice
length bounds their latency into the guest. It does not need to be the OS
sleep floor for that:

- Econet over AUN: the NFS ROM's handshake timeouts are in centiseconds, and
  the other stations are themselves emulated or on a real network with
  millisecond latencies.
- Serial at 19200 baud is about half a millisecond a byte, but the bridge
  buffers bytes and the ACIA receives them at emulated bit time, so a longer
  slice delays the first byte slightly and loses none.
- Pointer input: the quadrature engine paces counts in emulated time;
  anything under about 10 ms is imperceptible.

So a slice of about 1 ms would be safe for everything the server connects
to today, and the `io_pending` mechanism exists to let a transport that
genuinely needs it wake the timer early. What is not known is whether the
present rate costs anything that matters. On the i9 the pacing timer is 0.3%
of samples and the switches are cheap; the cost that would matter is kernel
time on a Raspberry Pi at speed 1, which user-space sampling does not count.

### The wake-up data from every host (December 2026)

The same characterisation was run on four more hosts on 2026-12-12, with the
v0.26.0 bundle as the before and a Release build of d844037b (the render-loop
change plus `BEEBIUM_PACING_QUANTUM_US`) as the after, Model B idle at speed
1, no client, 10 s windows, one run per cell on the Pis and Windows, two on
the Mac. The slice column is the request; the tick is what landed.

| Host | Measured quantum | Tick at the quantum | Tick at 1 ms requested | Process switches/s at 1x, quantum / 1 ms | Pacing-timer system time, quantum / 1 ms | Whole process at 1x, quantum / 1 ms | 10x ceiling, quantum / 1 ms |
|---|---|---|---|---|---|---|---|
| i9-12900, Debian 13 | 152 us | 205 us | - | 14,750 / - | 0.3% of samples | - | 7.50x / - |
| Raspberry Pi 5, Debian 13 | 151 us | 205 us | 1,052 us | 14,690 / 2,916 | 1.3% / 0.4% of a core | sys at most 1.4% / 0.6% | 2.83x / 2.86x |
| Raspberry Pi 400, Raspberry Pi OS 13 (busy host) | 159 us | 244 us | 1,115 us | 9,375 / 2,487 | 5.3% / 2.0% | user+sys 99.1% / 90.1% | 1.40x / 1.44x |
| Intel i7-8700B Mac mini, macOS 15 | 154 to 168 us | 258 us | 1,555 us | 11,700 / 2,005 | 1.6% / about 0.7% | sys 3.9% / 3.5% | 4.40x / 4.54 to 4.64x |
| Intel i5-7500, Windows 10 | 495 us | 881 us | 1,157 to 1,193 us | 3,120 / 2,380 | 0.7% / 0.7% | 35% / 35.6% (exact cycle time) | 3.40 to 3.46x / 3.43 to 3.53x |

Frame latency to one streaming Python client was unchanged by the slice on
every host (mean 40.0 ms; p99 within a run's noise, on the Mac growing by
about the slice length). The emulation thread's own user time did not move
with the slice anywhere. Per-host reports and raw outputs are kept with the
x86-64 data outside the repository.

What the data says:

- **The cost of the short slice is kernel time on the pacing timer and the
  emulation thread's futex wake, and it matters only on the slow hosts.** On
  the Pi 400 the quantum slice costs about nine points of a core at speed 1
  over a 1 ms slice, half of it kernel time, on a host whose whole margin
  above real speed is about thirty points. On the Pi 5 it is about one
  point; on the Mac and the i9 a few points of kernel time; on Windows
  nothing, because Windows already lands the 495 us request at 881 us, so
  its slice is the 1 ms slice.
- **A 1 ms slice loses nothing measurable anywhere**: ceilings unchanged
  within noise (slightly up on the Mac and Windows), frame latency
  unchanged, the emulation thread's work unchanged.
- **The sleep overshoot differs by platform and is not monotonic**: Linux
  x86-64 adds a constant 50 us (the default timer slack), the Pi kernels 85
  to 140 us, macOS about 1.55 times the request at every length, and
  Windows lands 250 us at 441 us but 495 us at 881 us. So a slice must be
  specified as the tick it should yield and calibrated per host at startup,
  the way the quantum is measured today, not as a sleep request.
- **Two of the three numbers are blind to this.** The 1x headroom estimate
  and the 10x ceiling are the emulation thread's single-core speed; they
  never see the timer or render threads' cost, and the headroom estimate is
  also unreliable under a frequency governor (Pi 5: 2.17x to 2.79x for one
  scenario) and on a power-managed Mac with a long slice (a 1 ms slice
  showed the emulation thread at 44% of a core instead of 25%, from the CPU
  idling deeper between bursts; a spinner on another core made the same run
  the cheapest measured). `performance.md` should say so. Compare 10x
  ceilings, and read whole-process CPU for the cost of pacing.
- **The render-loop change shifted one wake per tick onto the emulation
  thread**: at speed 1 the render loop is always waiting when the tick
  publishes, so every tick takes the signal's mutex and makes one futex
  wake there (Pi 5: the emulation thread's system time up one to two
  points headless, user time down the same). A shift, not a net cost, and
  it shrinks with the slice.

Done (988f0898, docs 7c17c102): `calibrate_sleep_request` starts at a 1 ms
request and scales it by target over landed for up to five measurements,
keeping the closest, clamped to the floor and twice the target; the server
logs the tick, the request and the floor. Pi 5: tick 205 us to 1,053 us,
switches 14,690/s to 2,917/s, process CPU at speed 1 46.7% to 42.9%, 10x
ceiling unchanged. Apple Silicon: the running tick sits about 13% above the
calibrated one (1,060 to 1,105 us). Stepped timers that cannot land within
10% keep the closest request; coarse timers settle at the floor.

Decision (Rob, 2026-12-12), as recommended: pace by a target tick of about 1 ms,
calibrated at startup so that the request yields that tick on the host
(request about 950 us on Linux x86-64, about 900 us on a Pi, about 650 us
on macOS, and on Windows the present quantum already does), keeping the
deficit controller as it is. The external-stimulus argument above allows
it; the `io_pending` early wake exists for any transport that later needs
sub-millisecond reaction. Nothing in the data argues for a shorter slice,
and the only host that gains much is the one with the least to spare.

## The render loop's poll (done, 66e9a031)

`Server::Impl::render_loop` (`src/service/include/beebium/service/Server.hpp`)
used to drain the pixel ring with `frame_renderer.process(...)` and, finding
it empty, sleep 100 us, doubling to 10 ms only while the machine was paused
or had not started. While the machine ran batches always arrived within
100 us, so the loop woke about 5,000 times a second at every speed: a third
of the process's wake-ups at 1x and nearly all of its idle wake-ups at 10x.
Nothing depended on that cadence; the ring holds far more than 10 ms of
output and clients present frames on their own schedule.

Now the `Machine` owns a `WakeSignal` (`WakeSignal.hpp`), notified in
`publish_progress()` after the pixel batches are published: once per run,
and at a pause, a breakpoint, a watchpoint and a step, which all publish.
The render loop drains the ring and, when it is empty, waits on the signal
with a 10 ms timeout as a safety net; `Server::stop()` wakes the wait. The
producer's cost is a fence and a relaxed load of a waiting flag; it takes
the lock and notifies only when the consumer is waiting. The consumer sets
the flag, fences, then rechecks the ring before sleeping: a Dekker pair, so
no publication is lost between the last look and the sleep. The Machine
still knows nothing of the Server.

Measured on the i9 (idle Model B, no client, Release, voluntary switches a
second over 10 s, two rounds each):

| | render-loop before | render-loop after | process before | process after |
|---|---|---|---|---|
| speed 1 | 4,960 to 4,980 | 4,960 | 14,910 to 14,960 | 14,910 to 14,960 |
| speed 10 | 4,960 to 5,050 | 93 | 9,950 to 10,070 | 5,090 |

At 1x the loop wakes once per pacing tick, the rate the poll found anyway;
the remaining 1x wake-ups are the pacing slice, which is the open question
above. The 10x ceiling is unchanged within noise (7.50 to 7.60x before,
7.65 to 7.74x after), and a client streaming 760 frames at 1x saw the same
intervals (mean 40.00 ms, p99 41.6 ms) on both builds.

## The ranked opportunities

A share s of the emulation thread removed raises the ceiling by about
s / (1 - s); the shares below are of the thread (percent of all samples
divided by 0.92). "Expected" assumes most, not all, of the share goes.

1. **Event-driven VIAs (written up, not taken; decided 2026-12-13).** Both
   6522s are ticked on both edges of every cycle and poll their peripherals
   through virtual calls each time (`update_port_pins`, the phi2 edges,
   `SystemViaPeripheral::update_*`, the Master's wrapping pair). About 21%
   of the thread in every scenario, plus `fold_irqs` (3.6%), which re-asks
   five IRQ sources every cycle for a level that changes a few hundred
   times a second. The arithmetic says +12 to +16% on the ceiling; the
   experience of this round says to expect +8 to +10% on the Pi, since the
   x86-64 shares over-promised wherever the win was fewer instructions
   rather than fewer dependent memory accesses (item 2 promised +9 to +12
   and gave +6; the serial quiet path promised +5 and gave +2 until its
   countdown redesign), and this is that kind of cost.

   Not taken now, for three reasons. The gain is headroom, not speed a
   user sees: at speed 1 every host we have runs the emulation thread well
   inside a core, and a Raspberry Pi 5 idles at 3.8x. The cost is the
   highest in the codebase: the VIAs are where cycle accuracy lives, and
   #327 was three timing faults in exactly this code, fixed by rules about
   which edge an access acts on; a timer that counts to its next expiry
   and catches up lazily must return, at any cycle, what the ticked model
   returns (the shift register, PB7, T1's reload, the IFR timing), so it is
   a redesign needing an exact oracle, not an optimisation. And the one
   configuration that might need it, the heaviest machine (a Master with a
   coprocessor and the Music 5000) at real speed on the slowest host (a Pi
   400), has not had its margin measured since the round began moved the
   ceilings by 25 to 35%.

   If it is taken up, in two bounded steps, each under the 2% rule. First,
   measure: the VIAs' share in a Pi 5 and Pi 400 profile, and that
   heaviest configuration's real-speed margin on the Pi 400; a comfortable
   margin ends the item here. Second, the cheap half only: keep the timers
   ticking every cycle, replace the per-edge virtual polls of inputs that
   change rarely (the keyboard column, CA1 from vsync, the analogue
   buttons, the RTC) with change flags their sources set, and recompute
   the IRQ fold only when a source changes. That removes the cost of
   polling without touching the timing model, so the existing VIA suites
   are the oracle; expected +4 to +6%. The full event-driven timer
   redesign is not proposed on the present evidence.

2. **Pixel-batch metadata and the ring hand-off (done as far as it pays,
   057e4241, December 2026).** About 8 to 10% of the thread; expected +9 to
   +12%, of which about +6% arrived. The ring's slot format is unchanged, so
   the ring content itself was the oracle: 7d2f89c4 hashes every batch and
   every vsync stamp over fifteen scenes on the Model B and the Master
   (every MODE, a custom width, cursors, interlace off, the teletext
   attributes, R9 and ULA changes mid-frame, a queue left full) and the
   header gives the re-record procedure. The oracle found a latent fault
   first: the Video ULA set a bitmap batch's type before writing pixel 0,
   whose nibble carries it, so every drawn bitmap batch had been typed
   Nothing since the emitters were written; only the frame renderer's
   teletext test reads the type, so nothing visible depended on it.
   31238dc5 sets the type after the pixels (as the SAA5050 already did) and
   re-records the hashes; b38cc4ac fixes a diagnostic test that had relied
   on the clobber. 057e4241 then does the hand-off: the metadata's four
   nibbles are composed as two words (the flags and type per tick, the
   geometry when its inputs change) and ORed into the batch, replacing
   eight read-modify-writes of nibbles just stored; and `OutputQueue`
   gains a slot cursor (`stage_slot`) that hands out and stages one slot at
   a time from a held span, so a batch is written straight into the ring
   instead of being copied from a stack batch after a per-batch span fetch.
   `stage`, `reset` and a replaced queue drop the cursor. Hashes
   byte-identical; full ctest 4,807. Measured on a Raspberry Pi 5 at 10x,
   pairs of before and after runs: Model B idle 3.58x to 3.82x (+6.6%),
   mode2 +0.8%, Master idle +1.5%. Two further steps were built, measured
   and dropped under the 2% rule, patches kept outside the repo: the
   emitters returning their pixels as two words built in registers (with
   the cursor XOR one masked operation) gained +0.6% on idle over four
   interleaved rounds and nothing on mode2, and the SAA5050 half alone
   +0.3%: once the read-modify-writes and the copy are gone, the compiler
   already keeps the stack batch in registers. A single decode of the
   metadata per batch on the consumer side cut the render thread's CPU per
   1x by 1 to 2% on idle but raised it 2.6% on mode2, with ceilings
   unchanged; a perf profile of the render thread showed the accessors'
   bitfield extractions already cheap, the thread's cost being the
   per-pixel BGRA conversion and the frame-buffer stores. An untried next
   lever there is a 4,096-entry table from the 12-bit colour to BGRA32 (16
   KB, L1-resident) in place of the per-pixel shifts. Emitting a run of
   batches per character row was not attempted: it needs CRTC lookahead or
   a change in what a tick produces, for the share the cursor took.

3. **A page table for memory dispatch (done, 0e1f39df, December 2026).**
   The region bounds are template parameters, so `MemoryMap` now builds a
   256-entry page table at compile time: each page belongs to the first
   region in order that covers the whole page; a page several regions share
   (&FE on every variant) walks the old chain; a page no region touches is
   unmapped. Three handler tables (read, peek, write) make an access one
   load and one call, mirror applied. First-match order, mirrors, open bus
   and bus stretching are unchanged, and an exhaustive test checks every
   address against the old rule. Every variant gets it. Measured on a
   Raspberry Pi 5 at 10x, two runs each: Model B idle 3.04x to 3.29x (+8%),
   mode2 2.91x to 3.17x (+9%); Master idle 2.66x to 3.01x (+13%), mode2
   2.50x to 2.79x (+12%), above the estimate. The Master TU's peak compile
   memory rose 2%. The Master's paging decision was not folded in: after
   the change the only memory-dispatch symbol left in a Master profile is
   the sideways read handler at 0.8%, and the paging checks are inlined
   into the CPU binding, so a rebuilt paging table would risk exactness for
   little.

4. **Idle peripherals ticking every cycle (serial side done, December
   2026, four commits; sound found already done).** The x86-64 profile put the serial ULA,
   cassette path and ACIA with nothing attached at 5.9% and the silent
   SN76489 at 7.5%. b767d03e gives the serial ULA a quiet path: when nothing
   is attached or moving and the ACIA is idle, a ULA clock advances only
   counters (the ULA clock count, the dividers, the /CTS refresh count, the
   RS423 level count, the ACIA's transmit bit counter); the ULA caches the
   conditions only it can change, cleared by every setter, write and reset,
   and asks the ACIA, /CTS and the deck on every clock. No serial or cassette
   test changed. Measured on a Raspberry Pi 5, idle at 10x, five interleaved
   runs each: 2.96x to 3.03x, about +2%, short of the +5% the x86-64 shares
   suggested; the remaining per-tick polls cost a pointer test each, and
   batching the quiet clocks under a countdown would mean catching the
   counters up lazily on every ACIA access and deck change, judged not worth
   it for what is left. The sound filter's early return at rest already
   exists (a4d8f37a, #342, in the profiled build), so the 2.9% seen in
   `apply_lowpass` is the at-rest test itself; caching it in a per-channel
   flag was exact but gained nothing measurable on the Pi, so it is not in.
   Two further commits finished the serial side: 495cb509 reduces the
   per-clock quiet test to one cached flag the ACIA and the deck clear on
   any change, with the busy path out of line; 740deed4 makes a quiet tick a
   counter and settles the ULA's phase, dividers, refresh and level counts
   and the ACIA's bit counter in closed form before any change takes effect,
   checked by a randomised test against a ULA settled every tick. Pi 5 at
   10x: Model B idle 3.30x to 3.61x (+9%), Master idle 3.03x to 3.16x (+4%),
   reaching the bound a do-nothing quiet tick measured. The Master's 1770
   with no disc (0.6 to 0.9%) is untouched.

5. **The coprocessor plugin's fixed cost per sliver (done, December 2026).**
   About 14 of the plugin's 22 points were not the 65C02. Four commits:
   ff784f7a pushes the IRQ and NMI level into the coprocessor CPU only when
   it differs from the CPU's own device flags (exact across reset, since
   those flags survive one); d92dd0c0 keeps one "a breakpoint or watchpoint
   is set" flag so the two per-cycle debugger checks vanish when nothing is
   set; c9f6ec8d takes the integer division out of `cycles_due`'s common
   steps and gives `run_until` an early exit when the budget cannot afford
   a read; af2055c8 links every plugin with `-Bsymbolic-functions` and
   compiles the core and the 6502 library with `-fno-semantic-interposition`
   under GCC, so the plugin's hot calls into them no longer go through the
   PLT (ELF only; Mach-O and Windows DLLs do not interpose). The contract
   is untouched and no Tube test changed. Measured, tube scenario at 10x,
   two runs each: on a Raspberry Pi 5 (GCC 14, ondemand at 2.4 GHz) 2.07x
   before, 2.21x after the first three (+6.6%), 2.37x after all four
   (+14%); on an Apple Silicon Mac (clang) 4.86x to 5.00x (+2.5%, nearly
   all the IRQ/NMI change; the binding does nothing on Mach-O). Not yet
   measured on x86-64 Linux, the host the estimate came from.

Below the five, each 0.4 to 0.8% of all samples: the type-ahead queue's two
atomic loads per cycle, `++unpublished_steps_`, the empty Tube socket's
`host_cycle`, `EconetSocket::nmi_pending` with no Econet, `update_irq`'s
compare. The render loop's poll, which was about the wake-up rate rather than the
ceiling, is done (above).

## Release 0.26.1 against 0.26.0, measured (December 2026)

The round above shipped as 0.26.1. The two release tarballs were run on four
hosts on the day of release, scenarios interleaved before and after, two runs
each, with `tools/perf/profile_server.py` at v0.26.1: ceilings at 10x
(mean of two), and at speed 1 the idle Model B's process-wide context
switches a second.

| Host | B idle | B mode2 | Master idle | B + 65C02 | switches/s at 1x |
|---|---|---|---|---|---|
| Raspberry Pi 5, Debian 13 | 2.86x to 3.76x (+32%) | 2.74x to 3.46x (+26%) | 2.55x to 3.33x (+31%) | 2.06x to 2.71x (+32%) | 14,706 to 2,918 |
| Raspberry Pi 400, Pi OS trixie, shared with a server at 1.2 cores | 1.43x to 1.83x (+28%) | 1.33x to 1.67x (+26%) | 1.27x to 1.57x (+23%) | 1.00x to 1.33x (+33%) | 11,172 to 3,024 |
| Intel Mac, i7-8700B, macOS 15 | 4.45x to 5.97x (+34%) | 4.23x to 5.56x (+32%) | 4.07x to 5.13x (+26%) | 3.36x to 4.21x (+25%) | 13,109 to 3,059 |
| Apple Silicon Mac, M1 Max, macOS 14 | 6.52x to 8.35x (+28%) | 6.10x to 7.76x (+27%) | 5.89x to 7.36x (+25%) | 4.79x to 5.90x (+23%) | 14,034 to 3,206 |

The 0.26.0 Pi 400 tube figure is saturated: that build only just held real
time with a second processor on the loaded host. Process CPU at speed 1 fell
on the Pis (Pi 5 49.8% to 41.0%, Pi 400 97.8% to 76.6% of a core) but read
higher on both Macs (Intel 33.8% to 42.6%, Apple Silicon 20.5% to 56 to 67%)
with the named threads unchanged: the power-management artefact described
in `performance.md`, confirmed on the Apple Silicon Mac by keeping another
core busy (then 23.7% to 14.2%) and by forcing 0.26.1 back to the short
slice (19.4%). Quote the Macs' ceilings and switch rates, not their speed-1
CPU share. The reports and raw outputs are in the release-day folder beside
the December profiling folders (see below).

## What the i9 does not tell us

The machine is not representative of the users who report slowness: an
i5-8250U laptop (Kaby Lake Refresh, 1.6 to 3.4 GHz, 15 W) manages about 1.3x
of ceiling per GHz on that microarchitecture against about 1.6x per GHz
here, so it sits near 4.4x boosted and about 2x at base clock, where
background load and the wake-up rate start to matter at speed 1. The shares
above transfer; the headroom does not. The Pi figures in `performance.md`
are the other end of the range.

Not measured anywhere yet: the cost of an attached client (frame stream,
audio stream, heartbeat) at speed 1; kernel time per host; the Tube with a
busy coprocessor rather than a host polling an idle one.

## Where the raw data is

The perf outputs, per-scenario symbol reports, caller graphs, srcline tables
and the build and run scripts are kept outside the repository (they are
large and name the host). Ask for the x86-64 profiling folders of
2026-12-10 and 2026-12-11 by date. The method is `tools/perf/profile_server.py`
with the three added scenarios described above; the build recipe for a
symbolised static Linux server without Docker is: a Python venv with
`cmake` and `ninja` from pip, vcpkg bootstrapped at the manifest baseline,
the `x64-linux-static` triplet, and `-DCMAKE_CXX_FLAGS="-g
-fno-omit-frame-pointer"` on a Release configure. Note `perf annotate` on
perf 6.12 printed nothing for most symbols; `perf report --sort sym,srcline`
gives the lines.
