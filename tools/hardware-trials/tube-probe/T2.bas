10 REM Tube probe trials, part 2: MOS 3.20's Tube probe (&E375), byte
20 REM for byte, at 40 points through the frame: OSBYTE 19 (vsync),
30 REM interrupts off, D% x 503us, then the probe. 8 tries per point,
40 REM per Tube, over a random Mode 7 and a random Mode 0 screen.
50 ON ERROR PROCerr
60 DIM C% 200,N%(1,1,39),rbuf% 700:rptr%=rbuf%
70 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
80 FOR M%=0 TO 1
90 IF M%=0 THEN MODE 7:FOR I%=1 TO 920:VDU 32+RND(95):NEXT ELSE MODE 0:FOR A%=&3000 TO &7FFC STEP 4:!A%=RND:NEXT
100 FOR T%=0 TO 1:FOR D%=0 TO 39:FOR R%=1 TO 8
110 ?&75=&10*(1-T%):?&76=D%:CALL go:N%(M%,T%,D%)=N%(M%,T%,D%)+?&77
120 NEXT:NEXT:NEXT:NEXT
130 MODE 7
140 FOR M%=0 TO 1:S$="Mode "+STR$(7-7*M%)+":"
150 FOR T%=0 TO 1:D$="":S%=0:FOR D%=0 TO 39:D$=D$+STR$N%(M%,T%,D%):S%=S%+N%(M%,T%,D%):NEXT
160 PROCw("m"+STR$(7-7*M%)+MID$("intext",1+3*T%,3),D$)
170 S$=S$+" "+MID$("internalexternal",1+8*T%,8)+" "+STR$S%:NEXT
180 PROCw("show",S$):NEXT
190 PROCsave("R.PRB")
200 CHAIN "TUBE"
300 DEF PROCasm(O%)
310 P%=C%
320 [OPT O%
330 .go LDA #19:JSR &FFF4
340 SEI:LDA &FE34:STA sv:AND #&EF:ORA &75:STA &FE34
350 LDY &76:BEQ pz
360 .dy LDX #200
370 .dx DEX:BNE dx:DEY:BNE dy
380 .pz LDX #1:STX &FEE0:LDA &FEE0:EOR #1:LDX #&81:STX &FEE0:AND &FEE0:ROR A
390 LDA #0:ROL A:STA &77
400 LDA sv:STA &FE34:CLI:RTS
410 .sv EQUB 0
420 ]
430 ENDPROC
