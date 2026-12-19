# Appendix H - Disc Upgrade

Appendix H – Disc Upgrade
Ensure that the following ICs are present:–

IC 78       8271
ICs 79,80   7438
IC 82       74LS10
ICs 81,86   74LS393
ICs 83,84   CD4013B
IC 85       CD4020B
IC 87       74LS123

Disc Filing System in paged ROM socket
OS 1.00 or greater (IC 51)

On issue 1 or 2 circuit boards it will be necessary to connect
the two pads of link S8 with a wire link.

A switch-mode power supply must be present (i.e. not a
linear supply in a black case).

On issue 1, 2 or 3 boards, carefully cut the leg of IC 27, pin 9
(do not totally remove the leg). Cut the track connected to this
pin on the component side of the board between IC 27 and IC
89. Reconnect the cut IC leg to the east pad of link S9 with a
short length of insulated wire.

Ensure that the following link selections have been made:–

    S18 – NORTH
    S19 – EAST
    S20 – NORTH
    S21 – 2 x EAST/WEST
    S22 – NORTH
    S32 – WEST
    S33 – WEST

On issue 4 boards onwards, remove the connector from S9.

                              480
For details of the power connections see the diagrams below.
Figure H.1 shows the power supply connector on the BBC
microcomputer. Figure H.2 shows a standard disc drive
connector.

                                    TOP
                  0V                                0V

            +5 Volts                                +12 Volts
            1.25 Amps                               1.25 Amps

     NO CONNECTION                                  -5 Volts
                               BOTTOM               75mA

Figure H.1 – Auxiliary power socket on BBC Micro

                                          PRINTED CIRCUIT BOARD

                   +5V   0V   0V    +12V

Figure H.2 – Typical disc drive power connector

                              481
