# 3. OSBYTE & OSWORD

Entry parameters:
    A=3
    X determines output device(s)
    Y=0
        X bit   o/p selected if bit is set
          0     Enables RS423 driver
          1     Disables VDU driver
          2     Disables printer driver
          3     Enables printer, independent of CTRL B or C
          4     Disables spooled output
          5     Not used
          6     Disables printer driver unless the character is
                preceded by a VDU 1 (or equivalent)
          7     Not used

*FX 3,0 selects the default output options which are:
     RS423 disabled
     VDU enabled
     Printer enabled (if selected by VDU 2)
     Spooled output enabled (if selected by *SPOOL)

On exit:
    A is preserved
    X contains the old output stream status
    Y and C are undefined
Read/write output stream flag OSBYTE call

A=&EC (236) Read/write output stream flag OSBYTE call

Call address &FFF4
Indirected through &20A
<NEW VALUE>=(<OLD VALUE> AND Y) EOR X)

This call may be used to access the flag used by the OSBYTE call
described above.

6.3 OSBYTE & OSWORD calls
These two operating system calls are the real work horses of the
operating system. They provide a standard protocol for controlling
virtually all hardware facilities.

The principal parameter of both calls is the eight bit value passed in the
accumulator. This value determines the action of the call allowing a

                                    109
