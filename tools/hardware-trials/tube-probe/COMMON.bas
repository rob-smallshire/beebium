9000 REM Shared procedures, appended to every program by build_disc.py
9010 REM Results are key=value lines (CR-terminated) built in rbuf% and
9020 REM written with *SAVE. Zero page &8F tells an automated harness what
9030 REM is awaited (1 a key, ?&8E the question; 2 SHIFT+BREAK; 4 finished;
9040 REM 5 stopped); &70-&73 hold a marker that survives Break only.
9100 DEF PROCw(k$,v$)
9110 $rptr%=k$+"="+v$
9120 rptr%=rptr%+LEN(k$)+LEN(v$)+2
9130 ENDPROC
9200 DEF PROCsave(f$)
9210 OSCLI "SAVE "+f$+" "+STR$~rbuf%+" "+STR$~rptr%
9220 ENDPROC
9300 DEF FNh(x%)="&"+RIGHT$("0"+STR$~x%,2)
9400 DEF FNexists(f$)
9410 LOCAL h%
9420 h%=OPENIN f$
9430 IF h%=0 THEN =FALSE
9440 CLOSE#h%
9450 =TRUE
9500 DEF FNline(h%)
9510 LOCAL s$,c%
9520 s$=""
9530 IF EOF#h% THEN =s$
9540 REPEAT
9550 c%=BGET#h%
9560 IF c%<>13 THEN s$=s$+CHR$c%
9570 UNTIL c%=13 OR EOF#h% OR LEN s$>200
9580 =s$
9600 DEF FNget(f$,k$)
9610 LOCAL h%,s$,v$
9620 v$="":h%=OPENIN f$
9630 IF h%=0 THEN =v$
9640 REPEAT
9650 s$=FNline(h%)
9660 IF LEFT$(s$,LEN k$+1)=k$+"=" THEN v$=MID$(s$,LEN k$+2)
9670 UNTIL EOF#h%
9680 CLOSE#h%
9690 =v$
9700 DEF PROCshow(f$)
9710 LOCAL h%,s$
9720 h%=OPENIN f$
9730 IF h%=0 THEN PRINT " (not run)":ENDPROC
9740 REPEAT
9750 s$=FNline(h%)
9760 IF LEFT$(s$,5)="show=" THEN PRINT " ";MID$(s$,6)
9770 UNTIL EOF#h%
9780 CLOSE#h%
9790 ENDPROC
9800 DEF FNyn(p$,id%)
9810 LOCAL k$
9820 PRINT p$
9830 *FX15,1
9840 ?&8E=id%:?&8F=1
9850 REPEAT:k$=GET$:IF k$>="a" THEN k$=CHR$(ASC k$-32)
9860 UNTIL k$="Y" OR k$="N"
9870 ?&8F=0
9880 =k$
9900 DEF FNcmos(n%)
9910 A%=&A1:X%=n%:Y%=0
9920 =(USR&FFF4 AND &FF0000) DIV &10000
9930 DEF PROCsetcmos(n%,v%)
9940 A%=&A2:X%=n%:Y%=v%:CALL &FFF4
9950 ENDPROC
9960 DEF PROCerr
9970 ON ERROR OFF
9975 CLOSE#0
9980 MODE 7:REPORT:PRINT " at line ";ERL
9985 PRINT '"Press SHIFT+BREAK to start again."
9990 ?&8F=5:END
