# 4. Floppy Disc Hardware

This filing system behaves in the same way as other filing systems even
though the source or destination of the filing system data may not be a
data storage device.

The IEEE filing system differs from the filing system standard in the
following respects.

OSFILE - not supported
OSARGS - only filing system identification supported
OSGBPB - not implemented
OSFIND - only input and output (up to 16 channels)
OSFSC - limited implementation.

File handles given are in the range &F0 to &FF.

OSWORD call with A=&80 is used to invoke IEEEFS commands from
assembler.

The IEEEFS paged ROM claims 2 pages of absolute workspace and 1
page of private workspace

16.4 Floppy Disc Hardware

Introduction
When the model B was first launched by Acorn most people used the
cassette filing system and an attached audio tape recorder for storage
and retrieval of programs. In the intervening years the price of floppy
disc drives and control hardware has fallen dramatically. The stage has
now been reached where practically all serious users have at least one
floppy disc drive attached to their computer.

For everyday usage the typical user of the Acorn-BBC range will make
all accesses to the floppy discs via the DFS or ADFS filing systems.
However, the disc format employed by these filing systems (see the
appropriate user manual for details) is not compatible with most other
common computers like the IBM PC or CP/M machines. This normally
means that data transfer between these machines can only be effected
over a standard interface like the RS232 serial link. It would however
sometimes be useful to be able to read and write discs from other types
of computers. This would for example allow a colleague from overseas
to send you a disc written on his IBM PC and containing his memoires!
By directly controlling the floppy disc drive system you could actually
read his memoires into your BBC Micro.

                                   270
