# Tube probe trial results

The discs that came back from real Masters, each as it was returned, with the
decoder's `report.txt` and `reads.csv`. These are measurements: never rebuild
or overwrite them. A new run gets a new directory.

| Directory | Tester | MOS (as the file was named) | Probe at &E375 | CMOS | Test 3 |
|---|---|---|---|---|---|
| `2026-11-29-master-ukwebb-mos-3_20nt` | Richard Webb (UKWebb) | 3.20 "NT" | as MOS 3.20 | NOTUBE | skipped |
| `2026-11-29-master-ukwebb-mos-3_20f` | Richard Webb (UKWebb) | 3.20 "F" | differs from MOS 3.20 | NOTUBE | skipped |
| `2026-11-29-master-ukwebb-mos-3_50nt` | Richard Webb (UKWebb) | 3.50 "NT" | differs (MOS 3.50) | NOTUBE | skipped |
| `2026-11-29-master-ukwebb-mos-3_50f` | Richard Webb (UKWebb) | 3.50 "F" | differs (MOS 3.50) | NOTUBE | skipped |
| `2026-11-29-master-fesh0r` | fesh0r | 3.20 | as MOS 3.20 | TUBE, INTUBE, DFS | A no hang, B no hang |

All five agree on tests 1 and 2:
- With nothing fitted, the external Tube read &FF on every one of its 512
  reads per run, and MOS 3.20's probe never passed there.
- The internal socket and undecoded &FEC0 followed the screen (about 85
  distinct values over Mode 7 text, about 220 over random Mode 0) and passed
  the probe about a quarter of the time.

Tests 1 and 2 run the disc's own copy of the probe, so the MOS fitted doesn't
change them. Only test 3 goes through the MOS's reset code, and it ran on
fesh0r's machine alone. What "NT" and "F" mean in the file names is not
recorded here.
