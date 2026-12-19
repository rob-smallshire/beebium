# 1. Introduction

23 The One Megahertz bus &
cartridge interfaces
23.1 Introduction to the 1MHz bus
There are basically two routes which a user can take towards adding his
own hardware; the USER port and the 1MHz bus (on the Master series
this includes the ROM cartridge slot interfaces). The problem with the
USER port is that there are only 8 I/O lines and a couple of control lines.
For more complex peripherals, direct access to the 6502 address and data
buses is required. This interface is provided by the one megahertz bus.

Physically, the one megahertz bus interface has two different forms. On
all machines except the Compact and Electron it is found as a 34 pin
connector mounted at the front edge of the main circuit board. This
connector is accessed from underneath the keyboard. A buffered data
bus and the lower 8 bits of the address bus are connected to this socket
together with a series of useful control signals. An extended set of
signals are also available from the cartridge interface on the Master
series and Electron, albeit in slightly varying forms (see later). Whilst the
designer could use the one megahertz bus in innumerable different
configurations, Acorn has defined how the bus should be used to
maintain compatibility with other devices.

The standard uses of the one megahertz bus allow up to 64K bytes of
paged memory to be used as well as 255 memory mapped devices (plus
the paging register). Page &FC (commonly called “FRED”) is normally
assigned as the memory mapped I/O page and page &FD (commonly
called “JIM”) is normally assigned as the 64K memory expansion page.
Communication between FRED, JIM and programs should be
implemented using OSBYTEs &92, &93, &94 and &95.

Access memory mapped IO OSBYTEs
These OSBYTEs read or write bytes to the three pages of memory
mapped IO.

                                    402
OSBYTE calls
read      write       Memory addressed      Name
&92 (146) &93 (147)   &FC00 to &FCFF        FRED
&94 (148) &95 (149)   &FD00 to &FDFF        JIM
&96 (150) &97 (151)   &FE00 to &FEFF        SHEILA

Entry parameters:
    X = offset within page to be read or written
    Y = byte to be written (if write)

On exit:
    Y = byte read (if read operation)
    A is preserved
    C is undefined

23.2 “FRED” and Memory Mapped Hardware
In all Acorn-BBC microcomputers page &FC is reserved for peripheral
devices with small addressing requirements. These devices are normally
accessed via the 1MHz bus interface.

The Master can also access devices at page &FC in the cartridge slot (as
well as being able to access paged RAM and ROMs there). When
accesses are made to the cartridge slot rather than the older and slower
1MHz bus interface, these accesses are run from the system 2MHz clock.
Since only 1MHz or 2MHz accesses can be selected at any time, it is not
possible to use the cartridge interface for memory mapped hardware at
the same instant as 1MHz accesses are made. The access speed at these
addresses is controlled by the ‘IFJ’ bit in the Master ACCCON register,
and is supported by OSBYTE &6B (107). Take care when devices which
generate NMIs are being used on the 1MHz bus. It is necessary to ensure
that no interrupts can occur whilst the cartridge is enabled for access
because any 1MHz bus devices will then be switched out of page &FC.

                                  403
