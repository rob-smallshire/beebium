# 6. OS calls / vectors

The systems programmer should bear in mind the information laid out
in this chapter when writing software which will be required to work
across the Tube. A microcomputer with an active second processor is
referred to as an i/o processor.

18.6 Using OS calls and vectors
The operating system in the 6502 second processor implements most of
the OS routines available on the i/o processor as well as the vectors in
page &02. Most of these second processor operating system routines
involve passing the request across the Tube to the i/o processor where
the operating system proper performs the required function.

Each routine such as OSRDCH, OSWRCH etc. is implemented in the
second processor’s operating system at exactly the same address as on
the i/o processor’s operating system. Where the equivalent i/o
processor’s OS routine is indirected through a vector, the second
processor’s OS indirects its routine through a vector at the same
address.

The dialogue which is invoked across the Tube following operating
system calls is described in the following table. The operating system in
the second processor initiates communication with the host i/o
processor by writing a reason code to one of the tube registers which
defines which service is required. The Tube hardware causes an
interrupt to be generated in the i/o processor which then immediately
services the request from the second processor. Indiscriminate writing
to the Tube registers can crash the i/o processor by causing
unserviceable interrupts.

This table describes the data register set used by operating system calls
and the parameters exchanged across the tube as the call is invoked and
returns.

                                   332
