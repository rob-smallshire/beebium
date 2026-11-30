10 REM Master bus trials, part 3: the shadow window
20 REM With Y set (HAZEL at &C000-&DFFF holds the test code), for each
30 REM of X and E: which RAM, main or LYNNE, answers at &3000 for code
40 REM in main RAM, in HAZEL at both ends of &C000-&DFFF, and for an
50 REM instruction whose opcode is at &BFFF or &BFFE in sideways RAM
60 REM with its operand in HAZEL. Main &3000 holds the address of rm,
70 REM LYNNE's the address of rl: an LDA reads its low byte, a JMP
80 REM (&3000) goes there, and an STA of &E7 shows where it landed.
90 REM Interrupts are off for each probe; the bytes it changes in
100 REM HAZEL, sideways RAM, main RAM and LYNNE are all put back.
110 ON ERROR PROCerr
120 DIM Z% 700,rbuf% 900:rptr%=rbuf%:C%=(Z%+255) AND &FF00
130 FOR Q%=0 TO 2 STEP 2:PROCasm(Q%):NEXT
140 PROCroom(P%):PROCroom(rbuf%+900)
150 *FX114,1
160 MODE 7:PRINT "Bus trials 3 of 3: the shadow window"'
170 CALL fb
180 rptr%=rbuf%:PROCw("swr_bank",STR$?bank)
190 FOR c%=0 TO 3
200 ?cfg=(c% AND 1)*2+(c% AND 2)*2
210 L$="X"+STR$((c% AND 2) DIV 2)+" E"+STR$(c% AND 1)+": "
220 RESTORE 1000:FOR p%=0 TO 8
230 READ k%,e%,n%:?np=n%
240 j%=0:IF n% THEN REPEAT:READ a%,v%:ptl?j%=a% AND 255:pth?j%=a% DIV 256:ptv?j%=v%:j%=j%+1:UNTIL j%=n%
250 IF e%=0 THEN e%=pm
260 IF e%=1 THEN e%=pj
270 IF e%=2 THEN e%=pw
280 ?entry=e% AND 255:entry?1=e% DIV 256
290 IF e%<&C000 AND e%>&8000 AND ?bank>127 THEN r$="-" ELSE CALL go:r$=FNres(k%):PROCw("x"+STR$((c% AND 2) DIV 2)+"e"+STR$(c% AND 1)+"_"+STR$p%,STR$?res+","+STR$?rmain+","+STR$?rlyn)
300 L$=L$+r$:IF p%=2 OR p%=6 THEN L$=L$+" "
310 NEXT
320 PRINT L$:PROCw("show",L$)
330 NEXT
340 PROCw("show","(main: LDA JMP STA; HAZEL: C000 DFFC")
350 PROCw("show"," JMP STA; opcode at BFFF, BFFE)")
360 PROCsave("R.SHD")
370 CHAIN "MASTER"
400 REM M main, L LYNNE, B both (a store), ? neither, ! a pointer moved
410 DEF FNres(k%)
420 IF ?rmain<>&E7 AND ?rmain<>(rm AND 255) THEN ="!"
430 IF ?rlyn<>&E7 AND ?rlyn<>(rl AND 255) THEN ="!"
440 IF k%=2 THEN =FNst
450 IF k%=1 THEN m%=ASC"M":l%=ASC"L" ELSE m%=rm AND 255:l%=rl AND 255
460 IF ?res=m% THEN ="M"
470 IF ?res=l% THEN ="L"
480 ="?"
490 DEF FNst
491 IF ?rmain=&E7 AND ?rlyn=&E7 THEN ="B"
492 IF ?rmain=&E7 THEN ="M"
493 IF ?rlyn=&E7 THEN ="L"
494 ="?"
500 DEF PROCasm(O%)
510 P%=C%
520 [OPT O%
530 .rm LDA #ASC"M":RTS
540 .rl LDA #ASC"L":RTS
550 .pm LDA &3000:RTS
560 .pj JMP (&3000)
570 .pw LDA #&E7:STA &3000:RTS
580 .go SEI:LDA &FE34:STA sacc:AND #&30:ORA #8:STA base:STA &FE34
590 LDA bank:BMI g1:STA &FE30
600 .g1 LDX #0
610 .g2 CPX np:BEQ g3:LDA ptl,X:STA &70:LDA pth,X:STA &71:LDY #0
620 LDA (&70),Y:STA pto,X:LDA ptv,X:STA (&70),Y:INX:BNE g2
630 .g3 LDA &3000:STA m0:LDA &3001:STA m1
640 LDA #rm MOD 256:STA &3000:LDA #rm DIV 256:STA &3001
650 LDA base:ORA #4:STA &FE34
660 LDA &3000:STA l0:LDA &3001:STA l1
670 LDA #rl MOD 256:STA &3000:LDA #rl DIV 256:STA &3001
680 LDA base:ORA cfg:STA &FE34:JSR call:STA res
690 LDA base:STA &FE34:LDA &3000:STA rmain
700 LDA base:ORA #4:STA &FE34:LDA &3000:STA rlyn
710 LDA l0:STA &3000:LDA l1:STA &3001
720 LDA base:STA &FE34:LDA m0:STA &3000:LDA m1:STA &3001
730 LDX np
740 .g4 DEX:BMI g5:LDA ptl,X:STA &70:LDA pth,X:STA &71:LDY #0:LDA pto,X:STA (&70),Y:JMP g4
750 .g5 LDA sacc:STA &FE34:LDA &F4:STA &FE30:CLI:RTS
760 .call JMP (entry)
770 .fb SEI:LDX #4
780 .f1 STX &FE30:LDA &BFFF:STA t:EOR #&FF:STA &BFFF:CMP &BFFF:PHP:LDA t:STA &BFFF:PLP:BEQ f2
790 INX:CPX #8:BNE f1:LDX #&FF
800 .f2 STX bank:LDA &F4:STA &FE30:CLI:RTS
810 ]
820 sacc=P%:base=P%+1:bank=P%+2:np=P%+3:cfg=P%+4:res=P%+5:rmain=P%+6
830 rlyn=P%+7:m0=P%+8:m1=P%+9:l0=P%+10:l1=P%+11:t=P%+12:entry=P%+13
840 ptl=P%+16:pth=P%+24:pto=P%+32:ptv=P%+40:P%=P%+48
850 ENDPROC
1000 REM Kind (0 LDA, 1 JMP, 2 STA), entry (0-2: pm, pj, pw in main
1010 REM RAM), then the bytes to place: count, address and value pairs
1020 DATA 0,0,0, 1,1,0, 2,2,0
1030 DATA 0,&C000,4,&C000,&AD,&C001,0,&C002,&30,&C003,&60
1040 DATA 0,&DFFC,4,&DFFC,&AD,&DFFD,0,&DFFE,&30,&DFFF,&60
1050 DATA 1,&DFFD,3,&DFFD,&6C,&DFFE,0,&DFFF,&30
1060 DATA 2,&C000,6,&C000,&A9,&C001,&E7,&C002,&8D,&C003,0,&C004,&30,&C005,&60
1070 DATA 0,&BFFF,4,&BFFF,&AD,&C000,0,&C001,&30,&C002,&60
1080 DATA 0,&BFFE,4,&BFFE,&AD,&BFFF,0,&C000,&30,&C001,&60
