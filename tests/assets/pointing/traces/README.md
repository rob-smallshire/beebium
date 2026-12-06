# Recorded hands in AMX Art

Two pointer traces (#211), each a person drawing with the host's pointer in
the AMX Super ROM's built-in Art on 2026-12-05, recorded by the server with
`BEEBIUM_POINTER_TRACE_FILEPATH` (see `docs/cli.md`). They are replayed in
`tests/test_amx_mouse.cpp`.

The machine, for both: a Model B with MOS 1.20, the AMX Super ROM 3.41 in
slot 13, DFS 2.26 in slot 14 and BASIC 2 in slot 15, the Acorn 1770 disc
controller with two empty drives, no cassette, the AMX Mouse with its default
configuration, speed 1, starting in mode 7 without auto-boot. Art was started
with `*POINTER ON`, CTRL-BREAK and `*ART`, and no disc. The traces predate the
lines that now describe the machine at the start of a trace.

The exercise, for both: slow circles drawn with the button held, two fast
strokes ending in a dead stop, ten seconds still with the button held, then
the finger lifted and put back. Each trace ends a few seconds after the
pointer left the display.

- `art-hand-servo.txt`: recorded under the servo law, the follower that asks
  each frame for the whole error between the hand and the guest's pointer.
- `art-hand-motion.txt`: recorded under the law that sent the hand's motion
  first and the error only as a bias, since withdrawn.

Both were recorded before counts were paced, and show the ROM reading single
counts the wrong way in the circles.

# A scripted hand in Quest Paint

`quest-paint-sweep.txt` (#211) was recorded by the server on 2026-12-06 with
`BEEBIUM_POINTER_TRACE_FILEPATH`, the machine as its header says: a Model B
with Watford's Quest Paint 1.10, a PALPROM, in slot 13, DFS 2.26 in slot 14,
the Acorn 1770 and the AMX Mouse, with `*PAINT` typed and no sidecar
descriptor for the ROM. The hand is a script driving PointerService: to each
edge of the screen with a second and a half there, the centre, six seconds
of circles, then six points held a second each. It is replayed in
`tests/test_amx_mouse.cpp`, where the search must find and place Quest
Paint's own words unaided.
