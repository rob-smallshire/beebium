# 4. RAM Access Control

<NEW VALUE>=(<OLD VALUE> AND Y) EOR X

On exit:
    X=0 on the Electron
    X=1 on the B+
    X=&40 on a model A
    X=&80 on a model B

12.3 Paged ROM and RAM hardware control

          &FE30
            Bit       7      6   5     4     3     2    1     0

                    RAM
            use     select                 PR3 PR2 PR1 PR0

The ROM paging register on all machines is accessed at ‘Sheila’ address
&FE30. The lower 4 bits PR0-PR3 select which one of the 16 possible
paged ROMs (and RAMs) is resident in the memory map at &8000 -
&BFFF. The operating system keeps track of which paged ROM is being
used at any time, so it will change the register contents quite often.
Writing directly to this register is definitely not advised, especially from
BASIC or any other language; the current language could be switched
out of memory by mistake causing the whole machine to crash! Selection
of ROMs should always be left to the MOS.

The Master computers set bit 7 of the paging register to switch a 4K bank
of RAM into the memory map from &8000 - &8FFF. This segment of
RAM is used by the MOS during graphics operations. On the B Plus bit 7
selects 12K of RAM from &8000 - &AFFF. It is possible to load ROMs
into this area of RAM provided that they are less than 12K in length.
ROM data loaded in this way may be selected as the current language
using *FX142,128. Note however that any ROMs selected like this will
not be retained as the current language over a BREAK.

Details of the standard configurations of paged RAM and ROM and full
installation information is provided in section 17.2.

12.4 RAM Access Control
From the memory map diagram, it will be appreciated that fairly
sophisticated control must be exercised over memory accesses,
especially on the Master and B Plus. It is important to ensure that the

                                     161
correct memory bank is switched into the correct location before trying
to read or write data to that memory if the system is not to become an
inoperational mess. Luckily, this control of the memory is normally
handled by the MOS and the programmer does not need to worry about
switching banks of memory himself. However, for the systems
programmer writing filing systems or needing to exercise particularly
tight control over the memory, it can be necessary to switch segments in
and out of the main memory map. The remainder of this section covers
this by describing the operations of the ‘access control register’
ACCCON which is located at Sheila address &FE34.

&FE34 - B plus
  Bit      7       6      5       4        3          2      1      0

        shadow
  use    select

&FE34 - Master
  Bit      7       6      5       4        3          2      1      0

  use    IRR TST IFJ ITU                   Y         X       E      D

                                                                           0 use main memory for screen
                                                                           1 use shadow RAM for screen

                                                                   0 VDU driver uses main memory
                                                                   1 VDU driver uses shadow RAM

                                                            0 main memory at &3000 - &7FFF
                                                            1 shadow RAM at &3000 - &7FFF

                                                     0 VDU driver code at &C000
                                                     1 8K RAM at &C000 - &DFFF

                                          0 enable external Tube
                                          1 enable internal Tube

                                 0 1MHz bus at &FC00-&FDFF
                                 1 cartridge at &FC00

                         0 normal state (do not change)
                         1 hardware test

                  0 after IRQ processed
                  1 IRQ to CPU

                                               162
