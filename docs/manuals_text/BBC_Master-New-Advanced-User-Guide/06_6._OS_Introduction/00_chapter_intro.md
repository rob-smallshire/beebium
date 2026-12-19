# 6. OS Introduction

6 Introduction to the OS
The operating system is a complex piece of software designed to
provide a consistent and comprehensive range of routines servicing the
computer hardware.

Calls to the operating system allow characters to be sent to the screen,
key strokes to be read from the keyboard, data to be sent down the serial
port, etc. etc.

The operating system software is programmed into ROMs which
occupy the top 16 KB of the 6502 memory map from &C000 to &FFFF
(bar a gap for memory mapped i/o). In any of the example programs in
this book, calls are made to the operating system by calling sub-routines
within this memory. A typical call to write the letter ‘A’ to the screen
might look like this.
           LDA #65        \ ASCII code for 'A' is 65
           JSR &FFEE      \ OS write character routine

Many operating system routines make use of vectors stored in RAM.
These vectors are words of RAM (two-bytes) reserved for storing the
address of a particular routine. When a vectored OS call is used, the first
action of the operating system routine is to jump to the address held in
the vector. Thus the code in the OS write character routine used in the
example above looks like this:
           JMP (&020E)    \ &20E + &20F contain the address &E822

(note that &E822 is the address placed in the vector by the Master OS,
different values will be found in this vector on other microcomputers in
the Acorn BBC series)

The non-vectored write character routine in contrast looks like this:
           JMP &E822      \ the body of the routine is at &E822

Clearly the non-vectored write character routine will take less time to
execute but the existence of a vector stored in RAM enables the
interception of the operating system routine by a different routine. This
is of particular benefit where different filing systems may be used for
floppy disc drives, tape recorders or ROM cartridges. As each filing
system is selected, the filing system vectors may be altered to point at
the relevant filing system software. Thus programs which use the filing
system facilities will work similarly no matter which filing system is
selected. The operating system calls which load and save files will
remain unchanged but the actual body of the routines which perform
the work will depend on the address stored in the vector.

                                    100
The addresses of the vectors used by each of the operating system
routines are given in the sections below. Other vectors used to provide
access to facilities such as interrupts or buffer handling are described in
the appropriate chapters.

A well designed operating system consists of a limited number of sub-
routines, the actions of which are determined by parameters passed to
those sub-routines. The format of data passed to the operating system
calls should be consistent, as should the behaviour of the calls and the
return of data.

Subsequent versions of an operating system should provide the same
facilities as previous operating systems while allowing the use of new
facilities using the same type of calls. Good initial design allows for
continuous improvement and expansion with little disruption to the
original design. Applications software which uses operating system calls
correctly should continue to run with later operating system versions.

                                    101
