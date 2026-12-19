# 1 Overview

12 Memory
This chapter is primarily concerned with the physical access to memory.
The memory hardware and operating system calls controlling memory
access are described here. The memory allocated for use by specific sub-
systems is described in the relevant chapters. For information about
how memory is allocated and used by the operating system refer to
section 6.6.

12.1 Memory map overview
The 6502 series of microprocessor found at the heart of all Acorn-BBC
computers can address up to 64K bytes of memory and memory-
mapped hardware. Acorn have carefully allocated sections of this
limited sized memory map to provide a defined environment within
which all programs can operate.

As can be seen from the memory map illustrated in fig. 12.1, all Acorn-
BBC machines share a similar basic arrangement for the memory, with
additional features on the B Plus and Master machines. The shared
features provide for the lower 32K of memory to be RAM and the upper
16K to be mainly the MOS ROM with three 256 byte pages allocated to
memory-mapped hardware (see hardware introduction). The 16K
section in between contains paged ROM and RAM.

On the model B the first 12K of RAM is used for variable storage, system
use and program storage. The remaining 20K of RAM is allocated
between the screen and program storage depending upon the screen
mode used. Mode 0 uses the whole of this 20K whilst mode 7 uses only
1K. To overcome this severe limitation on available RAM, both the B
Plus and Master computers have a 20K ‘shadow’ screen which can
operate without occupying the RAM in the main memory map.

To achieve more space than 16K for application programs in ROM, the
ROMs are paged. A 4 bit paging register allows up to 16 different ROMs
to be addressed, considerably increasing the amount of software which
can reside in the machine. The Master is even more sophisticated, being
able to provide 4K of MOS workspace and 8K of filing system RAM
outside of the lower 32K RAM. The additional filing system RAM
overcomes the problem which occurred on earlier machines whereby
some filing systems grabbed parts of the lower 12K of RAM for their
own use, reducing the RAM available to the user.

                                  155
                                  Common Memory Map for all BBC Micros          Extra Memory for Master Series Computers                     Extra Memory for B+

                                                      &FFFF                              &FE00
                                   &FF00                                 Cartridge Bus
                                             SHEILA                                      &FC00
                                   &FE00                       MOS
                                              JIM              ROM                       &E000
                                  &FD00                        16K
                                                                         Filing System
                                             FRED                        RAM 8K
                                   &FC00
                                                      &C000                                                                          &C000

                                                                                                                                                          &B000
                                                                                            RAM   RAM        RAM          RAM
                                                               Paged                         4     5          6            7
                                   upto 16    Paged                                                                                               Paged
                                                              ROM/RAM
                                              ROMs                                                                                                RAM
                                                                16K
                                                                                            16K   16K         16K          16K                     12K
                                                                           MOS 4K

156
                                                      &8000                                                                          &8000                &8000

                                                               Video       Shadow                                                                Shadow
                                                              Memory        RAM                                                                   RAM
                                                               RAM          20K                                                                   20K
                                                                20K

      Fig 12.1 - The memory map
                                                      &3000                              &3000                                                            &3000

                                                               Main                                      (accessed via system VIA)
                                                              Memory                              CMOS
                                                               RAM                                RAM
                                                               12K

                                                      &0000
