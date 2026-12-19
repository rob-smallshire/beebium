# 3. OS calls

In comparison with many other manufacturers (most notably IBM and
compatibles) Acorn have been exceedingly generous by including an
operating system which provides interrupt driven buffered serial I/O
with hardware handshaking.

The use of the two data signals is straight-forward, but in comparison
with other serial interfaces there is a dearth of control signals. In
essence the Acorn design is a model of simplicity. The control signals
consist of a Request to Send output signal and a Clear to Send input
signal. The RTS line is asserted until the serial input buffer becomes full
and is re-asserted when the buffer empties again. The transmission of
characters is dependent on the presence of an asserted CTS line. If this
signal is lost then transmission is halted and only recommences when
the CTS signal is re-asserted. Clearly the RTS and CTS lines are
complementary and connecting two BBC micros together via the serial
port can be carried out by connecting the RTS and TD of each micro to
the CTS and RD of the other.

This use of RTS and CTS corresponds more closely with the Data
Terminal Ready and Data Set Ready signals of the EIA standard than
with the true RTS and CTS definitions, although it may be argued
otherwise.

Problems often arise when attempting to connect a BBC micro to a
peripheral device or another computer possessing a 25 pin connector.
Although Acorn are not the only manufacturers to use RTS and CTS as
the handshaking lines, it is rarely the case that just connecting these two
signals will be sufficient. Because of the wide variation in various RS232
implementations there are no golden rules for connecting different
devices together so that they always work. Several hardware devices are
available which act as protocol converters (like the Adder range of
Peripheral Managers!) which can sometimes overcome the direct
interfacing problems. It is hoped that the information given above will
help anyone attempting to interface their BBC microcomputer with
another computer or peripheral via the serial port.

15.3 OS calls for using the serial port
All the following calls relate directly to the RS423/RS232/Serial system.
The majority of these calls will not be implemented on the unexpanded
Electron and will be passed on to the paged ROMs as unknown
OSBYTE calls. The Master Compact requires the optional interface
chips to be inserted before its RS232 port can be used.

                                    240
