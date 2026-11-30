10 REM Master bus trials, part 4: how long the CPU takes to enter IRQ
20 REM User VIA timer 1 (one-shot, every other interrupt source off)
30 REM interrupts a sled of NOPs (2 cycles) or BIT zp (3 cycles). The
40 REM MOS passes the IRQ to IRQ1V; the handler waits p cycles (2-9,
50 REM NOPs and BIT zp) and reads timer 1's low byte. The read waits
60 REM for the 1 MHz clock, so the p at which the value steps shows the
70 REM entry time to the 2 MHz cycle: one cycle more moves every step
80 REM by one p. Each run is made twice. Saved as D.IRQ: for sled s,
90 REM timer start n (20-22) and p, byte (s*3+n-20)*16+(p-2)*2+repeat.
100 ON ERROR PROCerr
110 DIM Z% 1100,rbuf% 700,pd(9):rptr%=rbuf%:C%=Z%:db%=Z%+900
120 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
130 PROCroom(P%):PROCroom(rbuf%+700)
140 *FX114,1
150 MODE 7:PRINT "Bus trials 4 of 4: IRQ entry"'
160 m%=0:FOR s%=0 TO 1
170 IF s%=0 THEN FOR I%=0 TO 199:sl?I%=&EA:NEXT ELSE FOR I%=0 TO 199 STEP 2:sl?I%=&24:sl?(I%+1)=&70:NEXT
180 FOR n%=20 TO 22:?tn=n%:FOR p%=2 TO 9:?pv=pd(p%) AND 255:pv?1=pd(p%) DIV 256
190 FOR r%=0 TO 1:?got=0:CALL go
200 i%=(s%*3+n%-20)*16+(p%-2)*2+r%:IF ?got THEN db%?i%=?val ELSE db%?i%=0:m%=m%+1
210 NEXT:NEXT:NEXT:NEXT
220 OSCLI "SAVE D.IRQ "+STR$~db%+" +60"
230 sum%=0:same%=TRUE:FOR I%=0 TO 95 STEP 2:sum%=(sum%*3+db%?I%) AND &FFFFFF:IF db%?I%<>db%?(I%+1) THEN same%=FALSE
240 NEXT
250 A%=0:FOR I%=&E000 TO &FBFF:A%=A%+?I%:NEXT
260 RESTORE 1000:REPEAT:READ k%,e%:UNTIL k%=0 OR k%=A%
270 rptr%=rbuf%:PROCw("signature",STR$~sum%):PROCw("missed",STR$m%):PROCw("repeatable",STR$-same%)
280 IF m% THEN r$=STR$m%+" runs had no IRQ" ELSE IF k%=0 THEN r$="MOS unknown to Beebium" ELSE IF e%=sum% THEN r$="as Beebium" ELSE r$="NOT as Beebium"
290 IF NOT same% THEN r$=r$+", runs differ"
300 PROCw("show","Signature &"+STR$~sum%+": "+r$)
310 PROCsave("R.IRQ")
320 CHAIN "MASTER"
500 DEF PROCasm(O%)
520 P%=C%
530 [OPT O%
540 .go SEI:LDA &204:STA o1:LDA &205:STA o2
550 LDA #hd MOD 256:STA &204:LDA #hd DIV 256:STA &205
560 LDA &FE4E:STA sier:LDA &FE6E:STA uier:LDA &FE6B:STA sacr
570 LDA #&7F:STA &FE4E:STA &FE6E
580 LDA sacr:AND #&3F:STA &FE6B:LDA #&C0:STA &FE6E
590 TSX:STX ssp
600 LDA tn:STA &FE64:LDA #0:STA &FE65:CLI
610 .sl:]:P%=P%+200:[OPT O%
620 JMP dn
630 .hd JMP (pv)
640 .rd LDA &FE64:STA val:LDA #1:STA got:LDX ssp:TXS
650 .dn SEI:LDA #&7F:STA &FE6E
660 LDA uier:ORA #&80:STA &FE6E:LDA sier:ORA #&80:STA &FE4E
670 LDA sacr:STA &FE6B:LDA o1:STA &204:LDA o2:STA &205
680 CLI:RTS
690 ]
700 REM The pads: p% cycles of NOP and BIT zp, then JMP rd
710 FOR p%=2 TO 9:pd(p%)=P%:a%=p% DIV 2:IF p% AND 1 THEN a%=a%-1
720 IF a%>0 THEN FOR I%=1 TO a%:?P%=&EA:P%=P%+1:NEXT
730 IF p% AND 1 THEN ?P%=&24:P%?1=&70:P%=P%+2
735 ?P%=&4C:P%?1=rd AND 255:P%?2=rd DIV 256:P%=P%+3:NEXT
740 o1=P%:o2=P%+1:sier=P%+2:uier=P%+3:sacr=P%+4:ssp=P%+5:tn=P%+6
750 val=P%+7:got=P%+8:pv=P%+9:P%=P%+12
760 ENDPROC
1000 REM MOS sum of &E000-&FBFF (3.20, 3.50), then Beebium's signature
1010 DATA &CCA24,&1C04AB,&D3A1E,&1C04AB
1020 DATA 0,0
