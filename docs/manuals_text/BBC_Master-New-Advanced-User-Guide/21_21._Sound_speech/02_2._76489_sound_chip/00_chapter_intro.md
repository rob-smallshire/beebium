# 2. 76489 sound chip

21.1.8 Electron external sound OSBYTE call
Call address &FFF4
Indirected through &20A
A=&18 (24)

This call is only implemented on the Electron.

This call is used to select an alternative sound system.

Entry parameters:
    X contains an undefined parameter

On exit:
    A is preserved
    All other registers are undefined

21.1.9 Read/write external sound semaphore OSBYTE call
Call address &FFF4
Indirected through &20A
A=&E8 (232)

This call is only implemented on the Electron.
<NEW VALUE>=(<OLD VALUE> AND Y) EOR X

The old semaphore value is returned in X.

21.1.10 Reset Electron sound system OSBYTE call
Call address &FFF4
Indirected through &20A
A=&74 (116)

This call is only implemented on the Electron, where it resets the
internal sound system. This call has no effect on the B+, Master or
Compact. On the BBC model B a bad command error is generated.

21.2 The 76489 sound chip
The sound chip on the BBC microcomputer is in itself a very simple
chip. There are three channels for which the frequency and volume of
output can be defined. There is also a fourth white noise generator. The

                                    375
output from all of these channels is automatically mixed on chip. The
complex sound commands available from BASIC are very powerful but
require a large amount of time to process, especially if complex
envelopes are defined. In fast machine code programs it may sometimes
be advantageous to write directly to the sound chip. The example
program shows how this can be done. The data to be written into the
sound chip is first of all put onto the slow data bus. Note that interrupts
are disabled before this is started. The data defines which sound chip
register is updated, and with which parameters. The sound generator
write enable line is then pulled low for at least 8 µs then pulled high
again to write the data into the sound chip.

Sound chip register address field

         R2    R1    R0      Description
          0     0    0       Tone 3 frequency
          0     0    1       Tone 3 volume
          0     1     0      Tone 2 frequency
          0     1    1       Tone 2 volume
         1      0    0       Tone 1 frequency
         1      0    1       Tone 1 volume
         1     1     0       Noise control
         1     1     1       Noise volume

Tone generators

There are 3 tone generators. The frequency of each channel is
determined by 10 bits of data. F9 is the most significant bit. The
frequency of each channel can be calculated as :-

     frequency =               4,000,000
                    ----------------------------------
                    32 x 10 bit binary number

The volume level for each channel is variable to 16 different levels these
are:

                                        376
