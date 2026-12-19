# 5. RFS

multiplying the vector number by three and adding the vector space
address.

The procedure for a paged ROM to intercept a vector is:

(a)   Determine buffer number n
(b)   Establish extended vector space, V using OSBYTE &A8
(c)   Store new routine’s address in (V+3*n)
(d)   Store ROM number following address
(e)   Make copy of OS vectors contents if required for return
(f)   Store address (&FF00+3*n) in OS vector (&200+2*n)

It is usually a good idea to disable interrupts during this change-over so
that an interrupt routine is not able to use the vector during the change.

17.5 Serially accessed ROMs & the *ROM filing system
The BBC microcomputer and the Electron have been designed to use
software contained in ROM cartridge packs. The ROM packs which
plug into paged ROM sockets may contain up to about 16K of data
and/or programs. On the BBC microcomputer the facility also extends
to phrase ROMs (PHROMs) associated with the speech upgrade.
When the programs or data stored in these ROM packs are required it
may be loaded into user RAM in the same way as programs or data
may be loaded off tape or disc.

These ROM packs are intended to provide a reliable and rapidly
accessible medium for the distribution of programs. This product is very
useful for owners of tape based machines who would otherwise have to
rely upon the much slower and inherently less reliable medium.

The advantage to the software producer is that there is no requirement
for a special version of the program to be written. A system is required
for the formatting of the program for inclusion in a ROM pack but there
is no need to modify the program itself.

The *ROM filing system is a subset of the tape filing system. Paged
ROMs are interrogated to determine whether they contain information
intended for this filing system and are then serially accessed by the
*ROM filing system.

                                   313
