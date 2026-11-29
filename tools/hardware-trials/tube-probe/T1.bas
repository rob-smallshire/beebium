10 REM Tube probe trials, part 1: what an empty Tube reads
20 REM For each screen (Mode 7 random text, Mode 0 random bytes), Tube
30 REM (ITU internal, external) and address (&FEE0, and &FEC0 as an
40 REM undecoded control): 256 x (write 1, read, write &81, read), as
50 REM the MOS probe does, interrupts off. Run K% saves its 512 reads
60 REM (256 first reads, then 256 second reads) as D.V<K%>.
70 ON ERROR PROCerr
80 DIM C% 200,B% 512,H%(255),R$(7),rbuf% 700:K%=0:rptr%=rbuf%
90 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
100 FOR M%=0 TO 1
110 IF M%=0 THEN MODE 7:FOR I%=1 TO 920:VDU 32+RND(95):NEXT ELSE MODE 0:FOR A%=&3000 TO &7FFC STEP 4:!A%=RND:NEXT
120 FOR T%=0 TO 1:FOR J%=0 TO 1
130 IF J%=0 THEN A%=&FEE0 ELSE A%=&FEC0
140 ?(w1+1)=A%:?(w1+2)=A% DIV 256:?(r1+1)=A%:?(r1+2)=A% DIV 256
150 ?(w2+1)=A%:?(w2+2)=A% DIV 256:?(r2+1)=A%:?(r2+2)=A% DIV 256
160 ?&75=&10*(1-T%):CALL go
170 OSCLI "SAVE D.V"+STR$K%+" "+STR$~B%+" +200"
180 PROCtally:K%=K%+1
190 NEXT:NEXT:NEXT
200 MODE 7
210 FOR I%=0 TO 7:PROCw("show",R$(I%)):NEXT
220 PROCsave("R.VAL")
230 CHAIN "TUBE"
300 DEF PROCtally
310 LOCAL I%,V%,W%,S%,N%,Q%,X%,Y%
320 FOR I%=0 TO 255:H%(I%)=0:NEXT
330 FOR I%=0 TO 255:V%=B%?I%:W%=B%?(I%+256):H%(V%)=H%(V%)+1:H%(W%)=H%(W%)+1
340 IF ((V% EOR 1) AND W% AND 1) THEN S%=S%+1
350 NEXT
360 FOR I%=0 TO 255:IF H%(I%) THEN N%=N%+1
370 NEXT
380 R$(K%)="M"+STR$(7-7*M%)+" "+MID$("intext",1+3*T%,3)+" "+STR$~A%+" ok="+STR$(S%)+" n="+STR$(N%)
390 FOR Q%=1 TO 2:Y%=-1:X%=0:FOR I%=0 TO 255:IF H%(I%)>Y% THEN Y%=H%(I%):X%=I%
400 NEXT:IF Y%>0 THEN R$(K%)=R$(K%)+" "+RIGHT$("0"+STR$~X%,2)+":"+STR$(Y%):H%(X%)=0
410 NEXT
420 ENDPROC
500 DEF PROCasm(O%)
510 P%=C%
520 [OPT O%
530 .go SEI:LDA &FE34:STA sv:AND #&EF:ORA &75:STA &FE34:LDX #0
540 .lp LDA #1
550 .w1 STA &FEE0
560 .r1 LDA &FEE0:STA B%,X:LDA #&81
570 .w2 STA &FEE0
580 .r2 LDA &FEE0:STA B%+256,X:DEX:BNE lp
590 LDA sv:STA &FE34:CLI:RTS
600 .sv EQUB 0
610 ]
620 ENDPROC
