# Appendix G - US MOS differences

Appendix G – The American MOS differences
This Appendix outlines the fundamental differences between
the English and American BBC Microcomputers. The
hardware is basically the same in both machines, except for
minor changes in the video circuitry. The software in the
MOS is however somewhat different to cope with the
difference in television display frequency.

G.1 Text display

Both versions of the machine have eight screen modes. The
text resolution in each mode is:

Mode          United States              Britain
              columns x rows             columns x rows
0             80 x 25                    80 x 32
1             40 x 25                    40 x 32
2             20 x 25                    20 x 32
3             80 x 22                    80 x 25
4             40 x 25                    40 x 32
5             20 x 25                    20 x 32
6             40 x 22                    40 x 25
7             40 x 20                    40 x 25

G.2 Graphics modes

In the U.K version, the MOS regards the screen as 1280 points
horizontally and 1024 points vertically in all modes.

In the U.S version, the MOS regards the screen as 1280 points
horizontally (the same as in the U.K) and 800 points vertically
(compared with 1024 in the U.K).

                              478
G.3 Actual graphics resolution

The graphics resolutions available on the screen in the various
modes are:

Mode          United States              Britain
              Horiz. x Vert.             Horiz. x Vert.
0             640 x 200                  640 x 256
1             320 x 200                  320 x 256
2             160 x 200                  160 x 256
3             text only                  text only
4             320 x 200                  320 x 256
5             160 x 200                  160 x 256
6             text only                  text only
7             Teletext                   Teletext

G.4 Video frame period

In the U.K. the frame sync occurs at 50Hz. In the U.S, the
video frame sync occurs at 60Hz.

G.5 Memory usage

The amount of memory used by the screen memory is
different between U.K and U.S machines in some modes. The
value of HIMEM (the top of user memory) is:

Mode          United States              Britain
0             &4000                      &3000
1             &4000                      &3000
2             &4000                      &3000
3             &4000                      &4000
4             &6000                      &5800
5             &6000                      &5800
6             &6000                      &6000
7             &7C00                      &7C00

                               479
