10 REM Master bus trials, part 2: ROMSEL and ACCCON read back, and
20 REM what SHEILA reads where nothing may answer
30 REM ROMSEL: all 256 values, each written through mirror (v DIV 4)
40 REM AND 3 and read through mirror v AND 3 (D.ROM). ACCCON: the 128
50 REM values with TST (bit 6) clear, likewise (D.ACC). Interrupts are
60 REM off throughout; ROMSEL is put back from &F4, ACCCON as it read.
70 REM Decode: screen memory is filled with one byte (&5A, then &A5)
80 REM in Mode 7 and then Mode 0, so a stale-bus read returns that
90 REM byte. Each address is read twice in a row (D.D0-D.D3: the first
100 REM reads, then the second, in the order of the DATA at 1000).
110 ON ERROR PROCerr
120 DIM Z% 2400,rbuf% 900:rptr%=rbuf%
130 rb%=Z%:vt%=Z%+256:ab%=Z%+384:of%=Z%+512:db%=Z%+680:dd%=Z%+1000:C%=Z%+2230
140 n%=0:RESTORE 1000:REPEAT:READ a%,b%:FOR A%=a% TO b%:of%?n%=A%-&FE00:n%=n%+1:NEXT:UNTIL b%=&FEDF
150 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
160 PROCroom(P%):PROCroom(rbuf%+900)
170 *FX114,1
180 MODE 7:PRINT "Bus trials 2 of 3: read-back, decode"'
190 FOR I%=0 TO 127:vt%?I%=(I% AND &3F)+(I% AND &40)*2:NEXT
200 CALL rs:CALL ac
210 OSCLI "SAVE D.ROM "+STR$~rb%+" +100"
220 OSCLI "SAVE D.ACC "+STR$~ab%+" +80"
230 fr%=&FF:FOR I%=0 TO 255:fr%=fr% AND NOT(rb%?I% EOR I%):NEXT
240 fa%=&BF:FOR I%=0 TO 127:fa%=fa% AND NOT(ab%?I% EOR vt%?I%):NEXT
250 K%=0:FOR M%=0 TO 1:FOR S%=0 TO 1
260 *FX114,1
270 IF S%=0 THEN f%=&5A5A5A5A ELSE f%=&A5A5A5A5
280 IF M%=0 THEN MODE 7:FOR A%=&7C00 TO &7FFC STEP 4:!A%=f%:NEXT ELSE MODE 0:FOR A%=&3000 TO &7FFC STEP 4:!A%=f%:NEXT
290 CALL dc
300 OSCLI "SAVE D.D"+STR$K%+" "+STR$~db%+" +"+STR$~(2*n%)
310 FOR I%=0 TO 2*n%-1:dd%?(K%*2*n%+I%)=db%?I%:NEXT
320 K%=K%+1:NEXT:NEXT
330 *FX114,1
340 MODE 7
350 G$="":FOR I%=0 TO n%-1 STEP 4:G$=G$+FNg(I%):NEXT
360 rptr%=rbuf%
370 PROCw("romsel_as_written",STR$fr%):PROCw("acccon_as_written",STR$fa%):PROCw("groups",G$)
380 PROCw("show","ROMSEL bits read as written "+FNh(fr%))
390 PROCw("show","ACCCON bits read as written "+FNh(fa%)+" of &BF")
400 PROCw("show","FE00-0F "+MID$(G$,1,4)+"  FE18-3F "+MID$(G$,5,10))
410 PROCw("show","FE80-DF "+MID$(G$,15,24))
420 PROCw("show","(by 4: S stale, D decoded, M mixed)")
430 PROCsave("R.RBK")
440 CHAIN "MASTER"
450 REM Four addresses from i%, both reads, all four passes: S if
460 REM every read is the fill byte, D if none is, M otherwise
470 DEF FNg(i%)
480 LOCAL k%,j%,r%,c%
490 FOR k%=0 TO 3:FOR j%=i% TO i%+3:FOR r%=0 TO 1
500 IF dd%?(k%*2*n%+r%*n%+j%)=(&5A EOR (k% AND 1)*&FF) THEN c%=c%+1
510 NEXT:NEXT:NEXT
520 IF c%=32 THEN ="S"
530 IF c%=0 THEN ="D"
540 ="M"
600 DEF PROCasm(O%)
610 P%=C%
620 [OPT O%
630 .rs SEI:LDX #0
640 .r1 TXA:LSR A:LSR A:AND #3:TAY:TXA:STA &FE30,Y
650 TXA:AND #3:TAY:LDA &FE30,Y:STA rb%,X:INX:BNE r1
660 LDA &F4:STA &FE30:CLI:RTS
670 .ac SEI:LDA &FE34:STA sv:LDX #0
680 .a1 TXA:LSR A:LSR A:AND #3:TAY:LDA vt%,X:STA &FE34,Y
690 TXA:AND #3:TAY:LDA &FE34,Y:STA ab%,X:INX:CPX #128:BNE a1
700 LDA sv:STA &FE34:CLI:RTS
710 .dc SEI:LDX #0
720 .d1 LDY of%,X:LDA &FE00,Y:STA db%,X:LDA &FE00,Y:STA db%+n%,X
730 INX:CPX #n%:BNE d1
740 CLI:RTS
750 .sv EQUB 0
760 ]:ENDPROC
1000 REM The ranges read: CRTC and ACIA; the ADC to ACCCON, Econet
1010 REM INTOFF and INTON; the modem port, the ADLC and &FEC0
1020 DATA &FE00,&FE0F,&FE18,&FE3F,&FE80,&FEDF
