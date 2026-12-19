# 2. Installation

The language code should be assembled to run at this address, but the
service code should be assembled to run from &8000 as it will be
executed within the ROM in the I/O processor.
Executing Software in Paged ROMs

It is possible to execute machine code in a paged ROM in one of three
ways; via the language entry point after a reset, via the service entry
point when the operating system performs a service call or via an
extended vector (which is usually set up by a paged ROM in response to
a service call).

17.2 Paged ROM/RAM installation
In the BBC microcomputer there were originally only 5 ROM sockets but
with the addition of expansion hardware up to 16 paged ROMs may be
made available. The BBC Master microcomputer is supplied with the
equivalent of 7 paged ROMs already in the computer. A total of 64K of
sideways RAM is available for use as another 4 paged ROMs and the
two ROM cartridges can hold another 4 paged ROMs between them.
Three further ROM sockets may be found on the circuit board but this
does not mean that the Master can use more than a total of 16 paged
ROMs. Only one of the empty, on-board, sockets may be used without
interfering with use of the sideways RAM. Use of each of the other two
sockets leads to the loss of two 16K banks of sideways RAM.

The hardware for selecting ROMs was covered in section 12.3. Here we
consider the practical requirements which are necessary to install paged
ROMs and select sideways RAM.

It is useful to briefly consider the various chips which may be plugged
into the Acorn-BBC range of machines. Typically, commercially
available software will be shipped in EPROMs (Prgrammable Read Only
Memories). These are easily recognisable because of the window on top
which allows ultra violet light to illuminate the chip surface directly and
consequently erase it. These chips are initially erased or ‘empty’ with all
locations containing &FF. A programmer (many are available for the
BBC Micro) writes data into the chip, where it remains even when the
power is disconnected. The following EPROM types are commonly
used:
    EPROM    size          microcomputer
    2764     8K x 8        model B only
    27128    16K x 8       model B, B Plus & Master
    27256    32K x 8       model B, B Plus & Master
    27513    16K x 4 x 8   Master only (ROM cartridge)

                                   287
