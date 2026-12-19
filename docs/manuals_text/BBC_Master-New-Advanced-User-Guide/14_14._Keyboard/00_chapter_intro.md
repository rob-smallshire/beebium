# 14. Keyboard

14 Keyboard routines
This chapter describes the routines which control the keyboard. The
Master series computers, BBC model B and the Electron have different
keyboard matrix layouts and this should be kept in mind when
producing software which is intended to be compatible on all machines.

On the Master Compact additional use is made of the cursor keys as
part of the analogue joystick emulation. Further information about the
Compact joystick arrangements are described in chapter 20.

The BREAK key is a direct link to the 6502 reset line and does not appear
on the keyboard matrix of any of the Acorn BBC series machines.

The keyboard on the Master series computers consists of a total of 93
keys; 74 in the main keyboard section and 19 in the numeric keypad. The
Master Series computers have a different matrix arrangement from
model Bs to allow for the additional keys. The start-up option switch
found on the keyboard circuit board of the BBC model B micros has been
replaced by non-volatile memory on Master series computers.

The keyboard software in the operating system is interrupt driven. The
system 6522 constantly scans the keyboard matrix columns. When a key
is pressed an interrupt is generated and the scanning action of the 6522
is stopped. The keyboard reads the column counter to identify which
column of the keyboard has been selected. Each keyboard matrix row is
then examined to precisely locate the key. The keyboard software
operates a ‘2 key rollover’, which means that a second key press rapidly
after the first key press will also be recognised even if the two key
presses overlap.

Having scanned the keyboard matrix the internal key number of that key
is stored in the current keys pressed information and a flag is set to
indicate that a key has been pressed. At this stage the interrupt routine
returns to the foreground task.

The conversion of the internal key number to an ASCII code, with
adjustments according to the state of the SHIFT, CTRL keys etc., takes
place during the general background processing routine, which the
operating system checks every 10 ms. The operation is complete when
the final character value has been placed in the keyboard buffer.

                                   218
