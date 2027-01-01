# Computech Integra-B

Reference material for the `beebium-model-b-integra-b` machine variant
(GitHub issue #96): a BBC Model B fitted with the Computech Integra-B
expansion board and its IBOS ROM.

## Sources

| File | What it is |
|------|------------|
| `Integra-B User Guide for IBOS v1.20-Rev02a-Final.pdf` | The Computech user guide for IBOS 1.20, rebuilt as a searchable document by Ken Lowe (2024). Sections 8-2 (memory registers), 9-4 (fitting RAM/ROM) and 9-6 (write protection) define the hardware behaviour emulated. |
| `IntegraB.pdf` | KiCad schematic of the board (rev 1a), shared on Stardot by Ken Lowe, who amended the RTC sheet for compatibility with later CDP6818 parts. |

The Integra-B system disc is `discs/integra-b/INTWIN01.SSD` (40-track). It
holds the INTEGRA Windows 1.00 ROM image (`r.Windows`), its initialisation
program, BASIC procedure library, demo and documentation, and the GXR and
VIEW A2.1 shadow-RAM conversion utilities. It also has application notes
(`T.Apps`) and a mouse note (`t.cfgmse`). SHIFT+BREAK loads Windows into
bank 4.

Khazul, the remaining rights holder of the original Integra-B software and
hardware, has said it may be used in emulators such as Beebium
(<https://stardot.org.uk/forums/viewtopic.php?p=465436#p465436>).

The bundled ROM `roms/computech-ibos_1_26.rom` is IBOS 1.26 (2022), the
community-maintained rebuild of Computech's IBOS 1.20. It is compatible with
the 1.20 guide.

## Hardware, as emulated

- **Sideways slots** use full 4-bit decoding:
  - 0-3: the motherboard ROM sockets (ROM or empty);
  - 4-7: the board's two 32K static RAMs, always fitted;
  - 8-15: four socket pairs (8/9, 10/11, 12/13, 14/15). Each socket holds a
    ROM or is empty, or a pair holds one 32K RAM covering both of its slots.
    `--sideways` has to fit RAM to both slots of a pair.
- **ROMSEL `&FE30`** (write-only, mirrored to `&FE33`): bits 0-3 select the
  bank, bit 6 is PRVEN and bit 7 is MEMSEL.
- **RAMSEL `&FE34`** (write-only, mirrored to `&FE37`): bit 4 is PRVS8
  (`&9000-&AFFF`), bit 5 PRVS4 (`&8000-&8FFF`), bit 6 PRVS1 (`&8000-&83FF`)
  and bit 7 SHEN.
- **Shadow RAM** (20K) replaces `&3000-&7FFF` for the CPU when SHEN is set
  and MEMSEL is clear. The video circuitry always reads main memory.
- **Private RAM** (12K) overlays `&8000-&AFFF` according to PRVEN and the
  PRVS bits (guide 8-2 truth table). Shadow and private RAM are one 32K
  chip.
- **Reset:** both latches are cleared by the 6502 reset line, so by Break
  as well as power-on.
- **Real-time clock:** a CDP6818 (MC146818-compatible). The address goes to
  `&FE38` and data is read or written at `&FE3C`. Its IRQ output drives the
  CPU IRQ line, and its RESET pin is the 6502 reset line. By default the
  calendar follows host local time (plus whatever the guest sets), so the
  clock keeps real time across host sleep. `--integra-rtc clock=emulated`
  makes it advance with emulated time instead, from a given `time=`, which
  makes it deterministic (the integration tests use this). The periodic
  interrupt is always driven by emulated cycles.
- **Battery backup:** a launch starts from a board that has been set up,
  as if IBOS's Full System Reset and `*CONFIGURE LANG 3` had already been
  run and the clock set (`IntegraBBatterySeed.hpp`). A board launched with
  a Tube coprocessor attached (`--tube-65c02`, `--tube-65c102`, or a preset
  such as `model-b-integra-b-disc-65c02-copro`) is seeded `*CONFIGURE TUBE`
  as well (user register &0F bit 0 clear), so it boots with the Tube in; one
  without is NOTUBE, as after Full System Reset. That is the seed only: a
  saved machine keeps the CMOS its board holds, so one saved without a
  coprocessor and later launched with one still needs `*CONFIGURE TUBE` and
  Ctrl-Break (or `*TUBE ON`). Changes made during a session are not persisted
  between launches unless the machine is saved. The clock's registers and
  CMOS RAM can be read without side effects through
  `DeviceInspection.GetRealTimeClockState` (`bbc.real_time_clock.state` in
  Python, `bbc.realTimeClock.getState()` in TypeScript).
- **Write protection** works per RAM chip, so it always covers two slots.
  The protection groups are `slots-4-5` and `slots-6-7`, plus `slots-8-9` to
  `slots-14-15` for socket pairs fitted with RAM. Set them at launch with
  `--write-protect <group>`, or at runtime with
  `SidewaysService.SetSlotProtection`. IBOS's `*ROMS` shows protected banks
  as `P`.

RAM fitted in the socket pairs must be declared to IBOS, as the guide
explains (section 1-5). For example, a chip in socket 9 needs
`*FX162,127,31`; after Ctrl-Break the banner then reads `INTEGRA-B 160K`.
The same byte can be set before launch with `--nvram-byte 127=31`.

- **Configuration:** IBOS's configuration is a 128-byte store addressed as
  OSBYTE &A1 and &A2 address it: 0-49 the clock's CMOS RAM, 50-127 the
  board's private RAM at &8380+n (both battery-backed). Its `*CONFIGURE`
  words are the vocabulary `integra-b-ibos`, measured against IBOS 1.26:
  FILE, its D/N letter (`dnfs`), LANG (one bank, or two: without and with a
  coprocessor), INSERT/UNPLUG, MODE, TV, FDRIVE (0-7), CAPS/NOCAPS/SHCAPS,
  DELAY, REPEAT, IGNORE, TUBE/NOTUBE, BAUD, PRINTER, BOOT/NOBOOT, DATA,
  OSMODE (byte 50 bits 0-2), SHX/NOSHX (byte 50 bit 3) and ALARM (byte 51
  bits 0-5). A preset's `nvram` key, or `--configure "BOOT, OSMODE 4"`,
  `--auto-boot`, `--screen-mode` and `--nvram-byte`, lay over the seed until
  the machine has saved its own (`docs/preset-schema.md`). The keyboard
  links are ineffective with the board fitted (guide section 3-2), so
  `--links` and a preset's `startup` do not apply.
