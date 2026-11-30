10 REM Master bus trials, part 1: which addresses wait for 1 MHz
20 REM Times 256 reads (32 passes of 8 LDA abs, interrupts off) of each
30 REM address with User VIA timer 1, against RAM at &2000. The extra
40 REM 2 MHz cycles per read are 0 for a 2 MHz access and 1 or 2 for
50 REM one stretched to the 1 MHz clock. Reads only. Some rows set
60 REM ACCCON's X, Y, IFJ or ITU; ACCCON is put back after each run.
70 REM The Serial ULA (&FE10) is left out: a read of it is a write.
80 ON ERROR PROCerr
90 DIM Z% 400,rbuf% 900:rptr%=rbuf%:C%=Z%
100 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
110 PROCroom(P%):PROCroom(rbuf%+900)
120 N%=27:DIM ad%(N%),fl%(N%),ex%(N%),L$(N%),t%(N%)
130 RESTORE 1000:FOR I%=0 TO N%-1:READ ad%(I%),fl%(I%),ex%(I%),L$(I%):NEXT
140 *FX114,1
150 MODE 7:PRINT "Bus trials 1 of 4: bus speeds"'
160 FOR I%=0 TO N%-1:t%(I%)=FNtime(ad%(I%),fl%(I%))
170 PRINT L$(I%);TAB(8);t%(I%);" us";:IF I% MOD 2 THEN PRINT ELSE PRINT TAB(20);
180 NEXT
190 rptr%=rbuf%:d%=0:D$="":O$="":FOR I%=0 TO N%-1
200 x=(t%(I%)-t%(0))*2/256:IF x>=0.5 THEN s%=1 ELSE s%=2
210 PROCw("us_"+L$(I%),STR$t%(I%))
220 IF s%=1 THEN O$=O$+" "+L$(I%)
230 IF s%<>ex%(I%) THEN d%=d%+1:D$=D$+" "+L$(I%)+"="+STR$s%
240 NEXT
250 PROCw("show","1MHz:"+O$)
260 IF d%=0 THEN PROCw("show","All "+STR$N%+" as Beebium has them") ELSE PROCw("show","Not as Beebium (MHz):"+D$)
270 PROCsave("R.SPD")
280 CHAIN "MASTER"
300 DEF FNtime(a%,f%)
310 LOCAL I%,b%,t%
320 ?bits=f%
330 FOR I%=0 TO 7:lp?(1+3*I%)=a% AND 255:lp?(2+3*I%)=a% DIV 256:NEXT
340 b%=-1
350 FOR I%=1 TO 5
360 CALL go
370 IF ?h1=?h2 THEN t%=&FFFF-(?h1*256+?lo):IF b%<0 OR t%<b% THEN b%=t%
380 NEXT
390 =b%
500 DEF PROCasm(O%)
510 P%=C%
520 [OPT O%
530 .go SEI:LDA &FE34:STA sv:LDA &FE6B:STA sacr:AND #&3F:STA &FE6B
540 LDA sv:AND #&C1:ORA bits:STA &FE34
550 LDA #&FF:STA &FE64:STA &FE65:LDX #32
560 .lp:]
570 FOR I%=0 TO 7:[OPT O%:LDA &2000:]:NEXT
580 [OPT O%
590 DEX:BNE lp
600 LDA &FE65:STA h1:LDA &FE64:STA lo:LDA &FE65:STA h2
610 LDA sv:STA &FE34:LDA sacr:STA &FE6B:CLI:RTS
620 .sv EQUB 0:.sacr EQUB 0:.bits EQUB 0
630 .h1 EQUB 0:.lo EQUB 0:.h2 EQUB 0
640 ]:ENDPROC
1000 REM Address, ACCCON bits set, Beebium's MHz, label
1010 DATA &2000,0,2,RAM,&3000,4,2,LYNNE,&8000,0,2,SWROM,&C000,0,2,MOS
1020 DATA &C000,8,2,HAZEL,&FC00,0,1,FRED,&FC00,&20,2,FREDc,&FD00,0,1,JIM
1030 DATA &FD00,&20,2,JIMc,&FE00,0,1,FE00,&FE08,0,1,FE08,&FE18,0,1,FE18
1040 DATA &FE1C,0,1,FE1C,&FE20,0,2,FE20,&FE24,0,2,FE24,&FE28,0,1,FE28
1050 DATA &FE2C,0,2,FE2C,&FE30,0,2,FE30,&FE34,0,2,FE34,&FE42,0,1,FE42
1060 DATA &FE62,0,1,FE62,&FE80,0,1,FE80,&FE90,0,1,FE90,&FEA0,0,2,FEA0
1070 DATA &FEC0,0,2,FEC0,&FEE0,0,2,FEE0,&FEE0,&10,2,FEE0i
