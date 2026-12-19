# 10. Z80 2P

40 MODE 0
   50 block=&3000
   60 FOR I=block TO block+&4D80 STEP &500
   70   FOR J=0 TO &270 STEP 16
   80     I!(J)=-1:I!(J+4)=-1:I!(J+8)=0:I!(J+12)=0
   90     NEXT
  100   FOR J=&280 TO &4F0 STEP 16
  110     I!(J)=0:I!(J+4)=0:I!(J+8)=-1:I!(J+12)=-1
  120     NEXT
  130   NEXT
  140 *TUBE

18.9 Tube OSBYTE and OSWORD calls

Read/write Tube flag OSBYTE call

Call address &FFF4
Indirected through &20A
A=&EA (234)
<NEW VALUE>=(<OLD VALUE> AND Y) EOR X

The old flag value is returned in X. A value of 0 indicates that no Tube is
present; a value of &FF indicates that a Tube is present.

Read/write byte of i/o processor memory OSWORD calls

Call address &FFF1
Indirected through &20C
A=&05 (5) read i/o processor memory
A=&06 (6) write i/o processor memory

Entry parameters:
    X and Y registers contain the address of a 5 byte parameter block.
    This parameter block contains a 4 byte i/o processor address. The
    byte read is returned in the last byte of the block. If XY+2=&FE and
    XY+3=&FF then sideways RAM may be read.

18.10 The Z80 second processor
One of the chief reasons for the immense popularity of this particular
microprocessor is the adoption of Digital Research’s CP/M operating
system by many manufacturers using this microprocessor for their
microcomputers. Software designed to run under CP/M requires very
little modification to allow it to be used on a wide variety of CP/M
machines. Acorn have adopted CP/M as the operating system on the
Z80 second processor so that a vast library of software is potentially
available to users. Normally the only problem with using CP/M

                                    347
