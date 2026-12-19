# 2. User/Printer VIA

PB7 output signal can also be controlled by one of the interval timers.
The second timer can be programmed to count pulses on the PB6 input.

These outputs are capable of sourcing up to 1 mA at 1.5 volts in the
output mode. This allows direct drive of Darlington transistor circuits.

CB1, CB2 (port B control lines)

The port B control lines act as interrupt inputs or as handshake outputs
just like port A. They can also be programmed to act as a serial port
under the control of the shift register. These lines can only source 100µA.

22.1.2 Electrical specification
     Inputs
     Input voltage for logic 1     2.4 VDC minimum
     Input voltage for logic 0     0.4 VDC maximum
     Maximum input current         1.8 mA
     Outputs
     Output logic 1 voltage        2.4 VDC minimum at a load
                                   of 100 µA maximum (except
                                   PB0-PB7 1.5 VDC at 1mA)
     Output logic 0 voltage        0.4 VDC maximum when
                                   sinking up to 1.6 mA

22.2 The User/Printer VIA
Sheila addresses &FE60-&FE6F

All of the port A lines PA0-PA7 are buffered before being connected to
the printer connector. This means that they can only be operated as
output lines, but they do have a much larger drive capacity than do
unbuffered lines. CA1 can be used directly as described in the general
section on 6522s, but note that it is connected to +5 volts via a 4K7
resistor. CA1 normally acts as an “acknowledge” input to the computer
from the printer. CA2 usually acts as the printer STROBE output from
the computer.

                                   381
