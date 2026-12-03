# Pointing devices on the User Port: how other emulators do it

A survey of how B-Em, BeebEm (Windows core and the Mac port), b2, jsbeeb and MAME emulate the AMX Mouse, the Acorn Master 512 mouse and the Marconi RB2 tracker ball on the User VIA, and how their front-ends handle the host pointer. Written 2026-12-03 from the local checkouts named below and from the public sources listed at the end.

Checkouts read:

- B-Em: the local B-Em checkout
- BeebEm (Mac port of the Windows core): the local BeebEm Mac-port checkout
- b2: the local b2 checkout
- jsbeeb: the local jsbeeb checkout
- MAME: `src/devices/bus/bbc/userport/pointer.cpp` and `userport.cpp`, fetched from GitHub master

## 0. The hardware, as far as the sources agree

### Wiring

Three wirings appear, two of them documented by the original manufacturers.

| Signal | AMX (BBC B / Master) | Marconi RB2 / Acorn Tracker Ball and Acorn Master 512 mouse, on the user port (b2 calls this layout "Compact", after the Master Compact's own mouse connector, which routes to the same VIA lines; the 512 mouse is a user-port device with a different physical connector from the Compact's) |
|---|---|---|
| X pulse / X1 | CB1 | CB1 |
| Y pulse / Y1 or Y2 | CB2 | CB2 |
| X "direction" / X2 | PB0 | PB3 |
| Y "direction" / Y1 or Y2 | PB2 | PB4 |
| Left button | PB5 | PB0 |
| Middle button | PB6 | PB1 (unused on the two-button Master 512 mouse) |
| Right button | PB7 | PB2 |
| Unused | PB1, PB3, PB4 | PB5, PB6, PB7 |
| Button polarity | active low (0 = pressed) | active low; RB2 guide: "Output falls to 0V when button is pressed" |

Sources: the Marconi RB2 User Guide section 9 "User Port Connections" (OCR of the domesday86 scan): "The Tracker Ball outputs are fed directly into the user port with the port defined as an input. The CB1 and CB2 lines are used in conjunction with PB3 and PB4 for sensing pulses and determining the direction of rotation of the ball. The connections are: CB1 X1, CB2 Y2, PB0 Left switch button, PB1 Middle switch button, PB2 Right switch button, PB3 X2, PB4 Y1, PB5, PB6, PB7 not used". The AMX Mouse User Guide section 3.3: "only 5 bits of the port, and CB1,CB2 are used: This leaves bits 1,3 and 4 available for other uses." J.G. Harston's BBC Mice page gives the AMX column as CB1 X axis, CB2 Y axis, D0 X direction, D2 Y direction, D5/D6/D7 Left/Middle/Right, and the Compact/Marconi column as CB1 Xaxis, CB2 Yaxis, D0 Left, D1 Middle, D2 Right, D3 Xdir, D4 Ydir. MAME's `pointer.cpp` reproduces the RB2 table verbatim in its header comment (lines 14-25) and uses the same PB3/PB4 layout for the Master 512 mouse.

Note the RB2's asymmetry: on X the pulse line is X1 and the level line is X2, on Y the pulse line is Y2 and the level line is Y1. Phase order on Y is therefore the mirror of X, which is why MAME's Y case statement runs 3,2,1,0 while X runs 0,1,2,3 (`pointer.cpp:230-274`).

### "Direction + clock" is really quadrature

Every emulator surveyed, independently, models the "direction" bit as the second quadrature phase rather than as a stable level: the bit the ROM reads after the active CB edge gives the direction, and the bit is the opposite after the other edge. b2 is explicit (`BBCMicro_Update.inl:1079-1096`: toggle `mouse_signal_x`, then `amx_bits.x = !mouse_signal_x` for +dx and `= mouse_signal_x` for -dx, i.e. X2 = X1 XOR direction). BeebEm reaches the same result by "warping" (`UserVia.cpp:551-555`: set the bit for the direction, then `irb ^= xpulse` if PCR selects the falling edge). B-Em toggles the bit on alternate edges (`mouse.c:121-125`). MAME runs a four-phase Gray sequence on CB1/PB3. The RB2 guide confirms the device is raw quadrature ("2 trains of Square wave pulses ... The phase relationship between these pulses determines the direction"), and SmallyMouse2's author states the AMX mouse and the RB2 "were electrically identical" and differ only in pin-out. The AMX guide says "The Mouse simply plugs into the User Port"; no separate interface box is documented for the BBC version, and the conversion the Acorn User review mentions ("a small amount of electronics get the information in a form suitable for the Beeb") is the encoder pulse shaping, not a quadrature-to-direction decoder.

Consequence: a faithful emulation drives the pulse line and the level line as a quadrature pair, and the ROM's PCR edge selection then falls out naturally; there is no need to know what PCR the ROM programmed. Only BeebEm needs to inspect PCR, because it sets IFR bits directly instead of driving the CB inputs.

### Driver behaviour (AMX ROM, Harston's drivers)

The AMX ROM takes an interrupt per pulse: "As the Mouse is moved it generates hardware interrupts. These interrupts are used by the ROM to update various counters ... in the range (0-1279,0-1023)" (AMX guide section 4). `*SENSITIVITY sx [sy]` sets the amount added per interrupt to 2^sx (section 5.13); Harston measured "one count (mickey) equals 4 units" in the stock configuration. Harston's own driver: enable CB1 and CB2 interrupts in the User VIA, in the handler read IFR, "CB1 means X movement and CB2 means Y movement", read IRB, "a set bit increments the position and a clear bit decrements", write the bits back to clear; buttons are only read on demand, not in the handler. The AMX ROM also offers `*MCURSOR ON`, which turns counts into cursor-key presses instead of coordinates.

### Resolution and rates

- RB2: "Drive ratio: 200 pulses +/-5% for 1 full ball revolution in X or Y direction", 57 mm ball, so about 1.1 pulses per mm of ball surface (28 per inch). Quadrature at TTL levels, 60 mA max from the port.
- AMX: no counts-per-inch figure was found in the user guide, the Chris's Acorns page, Wikipedia or the period adverts. The CPC version is quoted at "max 300 mickeys per second" (cpcwiki), which is a rate, not a density.
- Measured interrupt rates: b2's author "Fastest I could get a Quest Mouse to interrupt the BBC was ~700 Hz" (`BBCMicro_Update.inl:27`). SmallyMouse2 generates up to about 3900 Hz of quadrature and ships a "Slow" link with a rate limiter "due to the limited update speed of VIA chips" in 8-bit machines; a Master owner reported AMX software failing "above a fairly low speed" with the limiter off.

## 1. B-Em

Files: `src/mouse.c` (154 lines), `src/mouse.h`, `src/uservia.c`, `src/via.c`, `src/6502.c`, `src/main.c`, `src/gui-allegro.c`, `src/config.c`, `README.md`.

### Devices and pins

Two devices, selected by global state: the AMX mouse (`mouse_amx`, a menu checkbox, `gui-allegro.c:598,1486-1488`, persisted as `mouse_amx` in `config.c:248,402`) and the Master 512 mouse, which is implied whenever the 80186 coprocessor is selected (`curtube == 3`).

- Pulse lines: CB1 for X, CB2 for Y, both devices (`mouse.c:124,143` via `uservia_set_cb1/2`, `uservia.c:34-40`).
- Level ("direction") bits: AMX PB0/PB2, Master 512 PB3/PB4 (`mouse.c:150-153`: `mouse_poll_x86(0x08, 0x10)` for the 512, `(0x01, 0x04)` for AMX).
- Buttons, active low: AMX left/middle/right = PB5/PB7/PB6 (`mouse.c:51-68`: button 1 clears 0x20, button 2 (Allegro's right) clears 0x80, button 3 (middle) clears 0x40); Master 512 left/right/middle = PB0/PB2/PB1.
- `uservia_read_portB()` returns the whole `mouse_portb` byte when either device is active (`uservia.c:212-215`); unused bits read 1 (`mouse_portb = 0xff`, `mouse.c:13`).

### Host motion to guest signal

Allegro `MOUSE_AXES` events deliver the OS pointer's relative `dx, dy`; `mouse_axes()` accumulates them, doubled for AMX, as-is for the 512 (`mouse.c:32-39`). `mouse_poll()` is called from `otherstuff_poll()` every 6th time, and `otherstuff_poll` runs every 128 CPU cycles (`6502.c:1079-1080,1104-1108`), so the mouse is serviced every 768 cycles, about 2.6 kHz.

Each service emits at most one edge per axis and consumes 2 units of the doubled delta, so one host pixel is one edge. It is gated on the guest having cleared both CB flags:

```c
static void mouse_poll_x86(int xmask, int ymask)
{
    if (uservia.ifr & 0x18)
        return;
    ...
        if (mouse_xff)
            mouse_portb ^= xmask;
        uservia_set_cb1(mouse_xff);
        mouse_xff = !mouse_xff;
```
(`mouse.c:104-126`). The flip-flop `mouse_xff` alternates the CB level so that each service is one edge; on the rising edge the level bit is inverted, on the falling edge it is the true direction, which is the quadrature relationship described in section 0. Note the gate tests both flags together, so pending X blocks Y and vice versa. PCR polarity is handled correctly for free, because `via_set_cb1()` applies the PCR edge test (`via.c:344-364`) and latches IRB when ACR latching is on; `via_set_cb2()` also refuses input edges while CB2 is in output mode (`via.c:366-376`).

### Host pointer handling

In the Allegro 5 build there is no capture, no cursor hiding and no warping: `main.c:507-508` installs the mouse and routes every `MOUSE_AXES` / `BUTTON_DOWN` / `BUTTON_UP` event to `mouse.c` (`main.c:729-738`) whether the pointer is over the window or not, and clicks on the window also reach the emulated mouse. The README still says of the Master 512 "click in the window to capture it, and press CTRL + END to release" (`README.md:441-442`), which describes the retired Allegro 4 GUI (`linux-gui.c:1308-1325`, `install_mouse()`/`remove_mouse()`); nothing in `src/*.c` grabs or hides the pointer today. There is no coincidence model: deltas only. The `mouse_stick` option maps absolute window position onto the ADC joystick instead (`mouse.c:40-43`). GitHub issue stardot/b-em#41 "Allegro5: Test/fix mouse emulation" was the port's own note that this needed checking.

## 2. BeebEm (Windows core; Mac port)

Files: `Src/UserVia.h`, `Src/UserVia.cpp`, `Src/BeebWin.cpp`, `Src/BeebWinPrefs.cpp`, `Src/6502core.cpp`, `XCode/Project/Src/BeebWin-mac.cpp`, `XCode/Project/Src/MacBridge/BeebEm-Bridging-Keyboard.cpp`, `XCode/Project/Swift/BeebSKView.swift`, `Help/menus.html`, `CHANGES.md`, `XCode/Project/mergenotes.txt`.

### Devices and pins

AMX mouse (`AMXMouseEnabled`, `UserVia.h:40`) and, when `TubeType == Master512CoPro`, the Master 512 wiring (`UserVia.cpp:539-548`: pulses 0x08/0x10, i.e. PB3/PB4; else 0x01/0x04, PB0/PB2). Buttons are a bitmask `AMX_LEFT_BUTTON=1, MIDDLE=2, RIGHT=4` (`UserVia.h:61-63`), inverted and placed at PB0-PB2 for the 512 or shifted to PB5-PB7 for AMX (`UserVia.cpp:258-275`), so PB5 left, PB6 middle, PB7 right, active low. An "L+R for Middle" option synthesises the middle button (`UserVia.cpp:260-264`). CB1/CB2 are not driven as inputs; the IFR bits are set directly (below).

### Host motion to guest signal

The core keeps a target and a current position, plus a separate delta accumulator for captured mode (`UserVia.h:52-58`). `AMXMouseMovement()` emits one count per axis per call, only if both CB flags are clear:

```cpp
void AMXMouseMovement()
{
	ClearTrigger(AMXTrigger);
	// Check if there is an outstanding interrupt.
	if (AMXMouseEnabled && (UserVIAState.ifr & 0x18) == 0)
	{
		int deltaX = AMXDeltaX == 0 ? AMXTargetX - AMXCurrentX : AMXDeltaX;
		...
				if (!(UserVIAState.pcr & 0x10)) // Interrupt on falling CB1 edge
				{
					// Warp time to the falling edge, invert the input
					UserVIAState.irb ^= xpulse;
				}
				// Trigger the interrupt
				UserVIAState.ifr |= 0x10;
```
(`UserVia.cpp:520-597`). Pacing: when the guest reads IRB, the read clears both CB flags (`UserVia.cpp:270,275`: `ifr &= 0xe7` for the AMX case) and, if the current position has not reached the target, schedules the next movement `AMX_TRIGGER = 250` cycles later (`UserVia.h:46`, `UserVia.cpp:281-288`); the trigger is polled from `UserVIA_poll()` (`UserVia.cpp:457`) and adjusted on cycle wrap (`6502core.cpp:3307`). So motion is paced by the guest's reads of IRB with an 8 kHz ceiling, and no edge is emitted while a previous one is unacknowledged. The host also calls `AMXMouseMovement()` directly on every pointer event (`BeebWin.cpp:2206,2227`), which can emit an edge immediately if the port is idle. Weakness: IRB reads clear CB2 even when PCR puts CB2 in independent-interrupt mode, and edges never pass through the CB input logic, so latching and handshake modes are bypassed.

### Host pointer handling

Two modes, chosen by the "Capture Mouse" option (`m_CaptureMouse`, `BeebWinPrefs.cpp:969`, menu `IDM_CAPTUREMOUSE`).

Uncaptured (the original design): `WM_MOUSEMOVE` maps the absolute client position onto a notional AMX coordinate space and sets the target, which the engine then walks the guest counter toward:

```cpp
AMXTargetX = x * m_AMXXSize * (100 + m_AMXAdjust) / 100 / m_XWinSize;
AMXTargetY = y * m_AMXYSize * (100 + m_AMXAdjust) / 100 / m_YWinSize;
```
(`BeebWin.cpp:2198-2208`). The space is chosen by the user from the AMX menu: "Map to 160x256 / 320x256 / 640x256" and "Adjust +50% ... -50%" (`BeebWin.cpp:3550-3610`, prefs `BeebWinPrefs.cpp:977-1032`, default 320x256 and +30%). The help text is candid about what this achieves: "Pick the one that gives AMX mouse movements that are slightly greater than the corresponding Windows mouse movements. You can then match up the AMX and Windows pointer positions by moving the Windows pointer to the edges of the BeebEm Window" (`Help/menus.html:525-536`). That is, coincidence is left to the user, relying on the guest clamping at its screen edges. The host cursor is visible unless the separate Options "Hide Cursor" is on (`WM_SETCURSOR`, `BeebWin.cpp:2492-2495`).

Captured (added in 4.17, 2021; `CHANGES.md:202-204`): clicking in the window calls `CaptureMouse()` (`BeebWin.cpp:2576-2578`), which registers for raw input, `SetCapture`, warps the cursor to the window centre, `ShowCursor(false)` and `ClipCursor` to the client rect (`BeebWin.cpp:5139-5171`). `WM_INPUT` raw deltas go to `ChangeAMXPosition()`, which scales with the same AMX size and adjust factors keeping a remainder, and adds to `AMXDeltaX/Y` (`BeebWin.cpp:2211-2228`, `2540-2557`). Release is Ctrl+Alt (`BeebWin.cpp:2353-2357`), toggling full screen (`BeebWin.cpp:3125-3130`) or focus loss; `ReleaseMouse()` unclips, re-centres and shows the cursor and the title loses its captured marker (`BeebWin.cpp:5176-5207`). In this mode there is no coincidence model.

Mac port: the Swift view always sends deltas (`useMovementDelta = true`, `BeebSKView.swift:15`), scaled oddly as `deltaX/640.0, deltaY/2256.0` into a 15-bit lparam (`BeebSKView.swift:88-96`), which the bridge turns into a fake `WM_INPUT` scaled by the window size (`BeebEm-Bridging-Keyboard.cpp:1048-1058`); `BeebWin-mac.cpp:46-97` then runs the Windows `WM_INPUT` path with `#ifdef __APPLE__` reading the deltas from lparam. Capture/clip/hide are compiled out for Apple (`BeebWin.cpp:5144,5180`). The porter's note: "The AMX mouse seems to be a bit broken (or I don't understand it). Probably best to not use any absolute positions, and just use the delta as if the mouse has been captured" (`mergenotes.txt:197`). Trackpad users get no middle button; the comment at `BeebSKView.swift:65` suggests Cmd+click.

Known complaints: `CHANGES.md:206` "Fixed bug where Master 512 mouse input would sometimes be reversed" (the pre-4.17 polarity handling); stardot thread t=5222 is about AMX ROM placement under BeebEm ("Pointer switched off at line 2025"), not about pointer handling; beebem-windows issue #86 reports the cursor "having a fit" when the frame-rate limiter is on, a pacing interaction rather than a mouse bug.

## 3. b2

Files: `src/beeb/include/beeb/BBCMicroState.h`, `src/beeb/src/BBCMicro.cpp`, `src/beeb/src/BBCMicro_Update.inl`, `src/beeb/src/6522.cpp`, `src/b2/BeebWindow.cpp`, `src/b2/BeebThread.cpp`, `src/b2/BeebConfig.h`, `src/b2/ConfigsUI.cpp`, `src/b2/debugger.cpp`, `doc/Overview.md`.

### Devices and pins

A per-config "Mouse" checkbox (`BeebConfig.h:74`, `ConfigsUI.cpp:419`) adds "a user port AMX/Watford mouse (B/B+/Master 128), or a Compact mouse (Master Compact/PC 128 S)" (`doc/Overview.md:444-445`). Two bit layouts as bitfields over one byte:

```cpp
struct AMXMouseDataBits { uint8_t x:1, _1:1, y:1, _2:2, l:1, m:1, r:1; };     // PB0 X2, PB2 Y2, PB5-7 L/M/R
struct CompactMouseDataBits { uint8_t l:1, m:1, r:1, x:1, y:1; };              // PB0-2 L/M/R, PB3 X2, PB4 Y2
```
(`BBCMicroState.h:123-148`). Buttons are stored inverted, so active low (`BBCMicro.cpp:2386-2416`). Pulses go to the VIA's real CB1/CB2 inputs: every update copies `mouse_data.value` to `user_via.b.p`, `mouse_signal_x` to `b.c1` and `mouse_signal_y` to `b.c2` (`BBCMicro_Update.inl:938-942`), and the R6522 model derives the interrupt from the level change against PCR on the phi2 trailing edge (`6522.cpp:716-719, 808-909`). The Compact layout is the one the Master 512 mouse and the RB2 use, so b2 covers the RB2's wiring under the Compact name but only for Compact machines (issue tom-seddon/b2#632 "Master Compact mouse: Not currently available!" is open).

### Host motion to guest signal

`AddMouseMotion(dx, dy)` just accumulates (`BBCMicro.cpp:2374-2381`). Edges are emitted on a fixed emulated clock, one per axis per tick, with no gating on the guest's reads:

```
// The mouse can interrupt the BBC as fast as you can move it, so strictly
// speaking there isn't really a clock. But having one ensures that IRQs can't
// come too rapidly. ...
// Fastest I could get a Quest Mouse to interrupt the BBC was ~700 Hz. So
// 2e6/2048 = ~975 Hz seems reasonable.
static constexpr uint64_t SHIFT_CONSTANTS(2MHZ, MOUSE_CLOCK, 11);
```
(`BBCMicro_Update.inl:22-30`). The tick is checked inside the sound update (`:1075-1121`); on each tick with `mouse_dx != 0` it toggles `mouse_signal_x` (the CB1 level, so one edge per tick), sets the X2 bit to `!signal` for +dx or `signal` for -dx, and steps `mouse_dx` toward zero. Y is the same with the sense reversed (`:1103-1116`), matching the RB2's mirrored Y phases. PCR polarity needs no special handling because the real CB input logic sees both edges. Backlog is unbounded: a fast flick queues counts that drain at 976 Hz, so the guest pointer keeps moving after the hand stops.

### Host pointer handling

Capture is a window command, "Capture mouse", with a settable shortcut that is `AlwaysPrioritized` (handled even if it overlaps BBC input, `BeebWindow.cpp:131`, `doc/Overview.md:128-130,333-334`), plus a "Capture on click" setting that captures when the display image is clicked (`BeebWindow.cpp:132,2915-2918`). `SetCaptureMouse()` is `SDL_SetRelativeMouseMode()`, which hides the cursor and delivers unbounded relative motion; on release it sends all buttons up (`BeebWindow.cpp:3985-3997`). While captured, `SDL_MOUSEMOTION` `xrel/yrel` go to the emulator thread as `MouseMotionMessage` and buttons as `MouseButtonsMessage` (`BeebWindow.cpp:854-874,1006-1010`, `BeebThread.cpp:1766-1785`); when not captured the same events feed Dear ImGui. Focus loss releases capture (`BeebWindow.cpp:810-816`), and the docs tell users to release by switching away with the OS shortcut (`Overview.md:123-125`). The title shows " (Mouse Captured)" (`BeebWindow.cpp:3558-3563`). No scaling, no acceleration, no absolute or coincidence model. A debug window shows the pending deltas and offers fake-motion buttons (`debugger.cpp:4160-4173`, `doc/Debug-version.md:493-496`). Issue #636 asks for the mouse to be hot-pluggable rather than a config flag.

## 4. jsbeeb

No User Port pointing device. `grep -ri mouse src/` finds only `src/mouse-joystick-source.js` (the host pointer's normalised window position as an ADC joystick, button 0 as fire), `src/via.js:473-475,653-680` (`mouseButton1/2` for that joystick) and `src/touchscreen.js` (the serial-port touchscreen for Domesday-style software). The VIA model has `cb1/cb2` inputs and PCR edge handling (`via.js:54-57,173-190`), so a user-port mouse could be added, but none exists.

## 5. MAME (`bbc_userport` slot devices `amxmouse`, `m512mouse`, `tracker`)

`userport.cpp:144,155,158` registers the three options; all are the one class `bbc_pointer_device` in `pointer.cpp` with different `pb_r()` and input ports.

### Pins

```cpp
uint8_t bbc_amxmouse_device::pb_r()  { return (m_buttons->read() & 0xe0) | (m_xdir << 0) | (m_ydir << 2) | 0x1a; }
uint8_t bbc_m512mouse_device::pb_r() { return (m_buttons->read() & 0x07) | (m_xdir << 3) | (m_ydir << 4) | 0xe0; }
uint8_t bbc_tracker_device::pb_r()   { return (m_buttons->read() & 0x07) | (m_xdir << 3) | (m_ydir << 4) | 0xe0; }
```
(`pointer.cpp:290-303`). AMX buttons PB5 left "Execute", PB6 middle "Move", PB7 right "Cancel", all `IP_ACTIVE_LOW` (`:136-139`); Master 512 PB0 left, PB1 unused, PB2 right (`:150-153`); tracker PB0/PB1/PB2 left/middle/right (`:164-167`). Unused bits read 1. X1 is `cb1_w`, Y is `cb2_w` (`:233,239,263,269`).

### Motion

A 1400 Hz timer (`device_reset`, `:210`) reads MAME's analogue `IPT_MOUSE_X/Y` (or `IPT_TRACKBALL_X/Y`) ports, takes the delta since the last tick and, if non-zero, advances one quadrature phase per axis per tick, forwards for positive and backwards for negative (`:218-288`). The X phases 0..3 are CB1=1, X2=1, CB1=0, X2=0; the Y phases run in the opposite order with CB2 and Y2 (the header comment notes the RB2's Y2-on-CB2 wiring). One count (one CB edge) therefore takes two ticks, so the ceiling is 700 counts per second per axis, and the step size per tick is one phase regardless of how large the delta was, so large deltas are dropped rather than queued (`m_x = x` after each tick). No gating on the guest. PCR polarity is left to MAME's 6522, which sees real CB level changes.

### Host pointer

MAME's generic input layer: the host pointer is grabbed and hidden when mouse input is enabled, with relative motion scaled by the port's `PORT_SENSITIVITY(100)` and the usual UI key to release; nothing device-specific. The AMX pin-out is also what SmallyMouse2 uses, so MAME's AMX layout has been exercised against real AMX software.

## 6. Comparison

| | B-Em | BeebEm | b2 | MAME | jsbeeb |
|---|---|---|---|---|---|
| Devices | AMX; Master 512 (implied by 80186) | AMX; Master 512 (implied by 80186) | AMX/Watford; Compact (same pins as 512/RB2) | AMX; Master 512; RB2 tracker | none |
| Pulse lines | CB1/CB2 via VIA input logic | IFR bits set directly | CB1/CB2 via VIA input logic | CB1/CB2 via VIA input logic | - |
| Level bits | PB0/PB2 or PB3/PB4, toggled on alternate edges | PB0/PB2 or PB3/PB4, inverted per PCR | PB0/PB2 or PB3/PB4, X2 = X1 xor dir | PB0/PB2 or PB3/PB4, 4-phase Gray | - |
| Buttons | PB5-7 / PB0-2, active low | PB5-7 / PB0-2, active low, L+R=middle option | PB5-7 / PB0-2, active low | PB5-7 / PB0-2, active low | - |
| Edge scheduling | every 768 cycles (~2.6 kHz), 1 edge/axis | 250 cycles after the guest reads IRB, 1 count/axis | every 2048 cycles (976 Hz), 1 edge/axis | 1400 Hz, 1 phase/axis (700 counts/s) | - |
| Waits for guest to clear IFR | yes, both flags | yes, both flags | no | no | - |
| Backlog | unbounded (accumulated delta) | unbounded (target or delta) | unbounded | dropped per tick | - |
| Absolute/coincidence | no | yes when uncaptured (map size + adjust %, user aligns at edges) | no | no | - |
| Capture | none (README stale) | click, raw input, clip, hide, centre warp; Ctrl+Alt releases | SDL relative mode; command/shortcut or click; focus loss releases | MAME generic grab | - |
| Cursor hidden | no | captured: yes; else "Hide Cursor" option | yes while captured | yes | - |
| Scaling | AMX x2 | window-to-160/320/640x256 with +/-% | 1:1 | sensitivity % | - |

## 7. Worth copying, worth avoiding

Worth copying:

- Drive the real CB1/CB2 inputs and let the VIA's PCR logic produce the interrupt (b2, B-Em, MAME). This makes PCR polarity, latching and the independent-interrupt mode correct for free and removes BeebEm's need to inspect PCR and to clear IFR on IRB reads.
- Model the "direction" bit as the second quadrature phase (all four cores agree); MAME's four-phase Gray sequence with the RB2's mirrored Y order is the cleanest statement, and it lets one engine serve the AMX, the Master 512 mouse and the RB2 with only the pin map changing.
- Rate-limit in emulated time with a documented ceiling tied to a measurement (b2's 976 Hz against a measured ~700 Hz; MAME's 1400 Hz phase clock), so counted deltas are pacing-independent.
- BeebEm's gate: do not emit the next edge while the guest still has the previous CB flag set. It stops a polling ROM from missing counts at any speed and is the only behaviour here that models "the ROM can only count what it has acknowledged". Gate per axis, not on both flags together (B-Em and BeebEm both block Y on X).
- b2's capture UX: a capture command whose shortcut is always honoured, "capture on click", release on focus loss, buttons forced up on release, a visible "(Mouse Captured)" state, and relative mode with the cursor hidden. BeebEm's Ctrl+Alt release and its re-centring of the cursor on release are also good.
- BeebEm's remainder-carrying scaler (`ChangeAMXPosition`), so fractional counts are not lost on each host event.
- b2's debug window showing pending deltas with fake-motion buttons; cheap and useful for tests.

Worth avoiding:

- Setting IFR bits directly and clearing both CB flags on every IRB read (BeebEm). It breaks independent-interrupt mode and bypasses latching and handshake modes.
- An unbounded backlog (B-Em, BeebEm, b2): a flick queues hundreds of counts that drain at the edge ceiling, so the guest pointer overshoots after the hand stops. Either drop like MAME or bound the queue and resynchronise.
- Making the user tune "map size" and "adjust %" and then align host and guest by dragging to the window edges (BeebEm's uncaptured mode). If coincidence is wanted, the emulator should own it: know the guest's coordinate space (the AMX ROM's 0-1279 x 0-1023 at 2^sx per count) or read the guest's position, and schedule the counts needed to close the gap.
- Routing pointer events to the emulated mouse without capture (B-Em today): clicks outside the display and motion over menus reach the guest, and the README promises a capture that no longer exists.
- Tying the Master 512 wiring to the presence of the 80186 (B-Em, BeebEm) rather than to a device choice; the same wiring is the RB2's and Acorn's own mouse's, and is useful on a plain Master.
- Treating the device as a per-config flag that cannot change at run time (b2 issue #636).
- Ad-hoc front-end scaling constants (the Mac BeebEm port's `/640.0` and `/2256.0`).

## Sources

Local: the files cited above in the four checkouts. Web: MAME `src/devices/bus/bbc/userport/pointer.cpp` and `userport.cpp` (GitHub master, Nigel Barnes); Marconi RB2 Tracker Ball User Guide, BBC Model B edition (domesday86.com scan, OCR'd locally); AMX Mouse User Guide (chrisacorns scan, OCR'd locally); Acorn User, September 1985, "On the Ball" (chrisacorns scan); J.G. Harston, "BBC Mice and Mouse Drivers" (mdfs.net/Info/Comp/BBC/Mouse) and his 1999 post (mdfs.net/Archive/BBCMicro/1999/08/31/145835.htm); Acorn Support Group Application Note 051 "Master 512: Mouse Driver Demo Program" (DOS Plus XIOS level only, no pin detail); SmallyMouse2 pages (waitingforfriday.com ?p=4 and ?p=827, GitHub wiki); stardot thread t=5222 "AMX Mouse Software"; GitHub issues tom-seddon/b2 #632 and #636, stardot/b-em #41, stardot/beebem-windows #86; cpcwiki AMX Mouse (CPC rate figure only).
