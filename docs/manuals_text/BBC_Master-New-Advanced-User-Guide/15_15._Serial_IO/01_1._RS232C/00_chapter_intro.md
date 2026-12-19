# 1. RS232C

15 Serial I/O (RS232/423)
A considerable amount of jargon and confusion surrounds the subject of
serial communications. Serial technology has been around for 150 years
or more and much of the terminology dates from the first
intercontinental serial transmission in 1866. The RS232 standard (a
much misused and abused term) dates from a proposal in 1959. The
formal standard is embodied in Recommended Standard Number 232,
Revision C from the Engineering Department of the Electronic
Industries Association (EIA RS232C) better known to most of us as
RS232. This document, written in the heavy stilted prose of the
professional engineer and laced with obscure and esoteric jargon, has
been responsible for much of the confusion about this ‘standard’. The
basic need for a standard method for the transmission of data between
computer devices has held the standard loosely together. As is often the
case in the computer industry the establishment of a market leading
product has greatly contributed to the standard. In the same way that
the Centronics printer interface became the parallel printer standard,
Hayes have influenced the serial I/O interface standard with their
modems.

There are a multitude of different sub-sets and super-sets of the RS232
standard and it appears that few manufacturers have the courage not to
include the magic characters RS232 in their publicity material. The truth
is that while complying to parts of the RS232 standard may impart the
legal right to call an interface RS232, in practice it can be an extremely
frustrating ordeal trying to persuade two such RS232 designated devices
to talk to each other.

The Acorn philosophy has been to trim the hardware link to the barest
minimum by using a minimum number of control lines. This does at
least reduce the number of decisions about which wire to solder to
which pin. The adoption of the RS423 standard in the first BBC Micro
and the subsequent return to RS232 in the Master Series may be ignored
as the serial hardware between the two machines seems largely
unchanged. The RS423 standard is intended to describe an RS232
compatible interface capable of use over greater distances.

15.1 The RS232C standard
This section does not propose to be an exhaustive description of the
RS232C standard but it is hoped that the information will provide a
greater understanding of the standard in the context of devices other
than the Acorn BBC series of microcomputers.

                                   233
