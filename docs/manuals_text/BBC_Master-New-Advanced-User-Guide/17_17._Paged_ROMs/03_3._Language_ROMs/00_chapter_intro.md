# 3. Language ROMs

Master computers are shipped with four internal banks of 16K sideways
RAM selected in ROM positions 4, 5, 6 and 7. These can be conveniently
loaded with ROM software from disc. Users who wish to plug in more
ROMs on the main board have to sacrifice the use of at least two of these
sideways RAMs. ICs 41 and 37 can each accept a 32K physical ROM
which may contain two ‘logical’ ROMs numbers 4/5 and 6/7
respectively.
ROM ID Link selecting RAM Link selecting ROM Socket
 6/7   LK19 WEST          LK19 EAST          IC37
 4/5   LK18 WEST          LK18 EAST          IC41

The remaining four ROM/RAM slots 0,1,2,3 address a cartridge plugged
into the socket on the keyboard. One cartridge contains ROMs 0,1 and
the other contains 2,3. To achieve extra ROM capacity, two 27513 chips
can be used in each cartridge. More details are available in section 23.7
which describes the cartridge hardware.

17.2.4 Installing ROMs in the Master Compact
The Master Compact is supplied with a 128K system ROM. As in the
Master, 16K is allocated to the MOS from &C000 to &FFFF and the
remaining 112K is allocated as 7 x 16K paged ROMs numbers 9-15. Four
16K paged RAMs are located as paged ROMs numbers 4,5,6 and 7.

In addition to the system ROM, there are four sockets on the Compact’s
main circuit board. Three of these are hard-wired to accept only 16K
EPROMs. The fourth can accept either a 16K or a 32K EPROM.
     Socket ROM ID   Type
     IC38     0/1  16K/32K
     IC23      2     16K
     IC17      3     16K
     IC29      8     16K

Since the ROM select to the cartridge interface also selects ROMs 0/1, it
is necessary to select the correct position of these ROMs using link PL11.
Setting this link SOUTH enables ROMs on the internal socket IC38
whilst setting the link NORTH enables ROMs in the cartridge ROM
module.

17.3 Language ROMs
The term language ROM is something of a misnomer given that
language ROMs need not contain languages. In the context of paged

                                   291
