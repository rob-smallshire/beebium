# 2. BASIC Assembler

2 The BASIC Assembler
One of the many attractive features of BBC BASIC is the incorporation
of a mnemonic assembler within the language itself. This provides a
powerful environment for the assembler and allows machine code to be
easily incorporated within BASIC programs. Hybrid BASIC/machine
code programs may often lead to the use of the best features of each
language, the speed of machine code when it is required, coupled with
the increased power of BASIC when speed is not of paramount
importance.

For users of older BBC model B’s the assembler facilities available are
dependent upon the version of BASIC that is resident in the machine. To
ascertain which version of BASIC is present type “REPORT” following a
BREAK. If the copyright message is dated 1981 then this is old BASIC
which will henceforth be referred to as Level 1 BASIC. If the message is
dated 1982 or later then this is new BASIC which will be referred to as
Level 2 BASIC. Level 4 BASIC as provided in the Master 128 and Level
40 BASIC as provided in the Master Compact are virtually identical to
Level 2 BASIC from an assembly language programmer’s point of view.
One minor change in level 4 and 40 is that register and EQU references
can be entered in lower case.

Users of later BBC model B’s, Electrons, 6502 second processors, and
Master series computers may ignore any comments specific to Level 1
BASIC.

Below is an example of a simple machine code program written using
the BASIC assembler.
   10 OSASCI=&FFE3
   20 DIM MC% 100
   30 DIM data &20
   40 FOR opt%=0 TO 3 STEP 3
   50   P%=MC%
   60   [
   70   OPT opt%
   80   .entry LDX #0        \ set index count (in X reg.) to 0
   90   .loop    LDA data,X  \ load next VDU parameter
  100            JSR OSASCI  \ perform VDU command
  110            INX         \ increment index count
  120            CPX #&20    \ has count reached 32 (&20) ?
  130            BNE loop    \ if not then go round again
  140            RTS         \ back to BASIC
  150   ]
  160   NEXT opt%
  170 !data=&04190416
  180 data!4=&00C800C8
  190 data!8=&00000119
  200 data!&C=&01190064
  210 data!&10=&000000C8

                                   6
