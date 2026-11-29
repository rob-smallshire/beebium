10 REM Master 128 Tube probe trials: the program the disc starts
15 REM build_disc.py keeps line 10's number and length even: on
16 REM Beebium the external probe reads &0E02/3 (raster 2 or 3), and
17 REM an odd byte there would let it pass in Break test B
20 REM Beebium issue 322; see README.md beside this file
30 M%=!&70:!&70=0
40 ON ERROR PROCerr
50 MODE 7:?&8F=0:?&8E=0
60 DIM rbuf% 700:rptr%=rbuf%
70 IF FNexists("S.BRK") THEN PROCback
80 IF FNexists("R.BRK") THEN PROCsummary:END
90 IF NOT FNexists("R.INFO") THEN PROCintro
100 IF NOT FNexists("R.VAL") THEN CHAIN "T1"
110 IF NOT FNexists("R.PRB") THEN CHAIN "T2"
120 PROCoffer
130 END
1000 REM Back from the Break of the Break test. The marker at &70
1010 REM survives a Break the machine came through; after a hang, the
1020 REM power cycle loses it. Nothing on this disc writes the CMOS.
1030 DEF PROCback
1040 LOCAL p$,r$,b%
1050 p$=FNget("S.BRK","phase")
1060 IF M%=&42525054 THEN r$="no hang" ELSE r$="HUNG"
1070 A%=&FD:X%=0:Y%=&FF:b%=(USR&FFF4 AND &FF00) DIV 256
1075 REM A flat CMOS battery can lose TUBE in the power cycle after a
1076 REM hang; without TUBE the MOS does not probe, so B would test nothing
1077 IF p$="A" AND (FNcmos(15) AND 1)=0 THEN PROCbrk(r$,STR$b%,"not run, TUBE lost",""):OSCLI "DELETE S.BRK":ENDPROC
1080 IF p$="A" THEN PROCgo("B",r$,STR$b%)
1090 PROCbrk(FNget("S.BRK","result_a"),FNget("S.BRK","break_type_a"),r$,STR$b%)
1100 *DELETE S.BRK
1110 ENDPROC
1120 DEF PROCbrk(ra$,ta$,rb$,tb$)
1130 rptr%=rbuf%
1140 PROCw("break_a",ra$):PROCw("break_type_a",ta$)
1150 PROCw("break_b",rb$):PROCw("break_type_b",tb$)
1160 IF rb$="" THEN PROCw("show",ra$) ELSE PROCw("show","A: "+ra$+"    B: "+rb$)
1170 PROCsave("R.BRK")
1180 ENDPROC
1190 REM The Break test is offered only when TUBE is configured already
1200 REM (with NOTUBE the MOS does not probe), and only if wanted.
1210 DEF PROCoffer
1220 LOCAL a$
1230 CLS:PRINT "Tube probe trials: tests 1 and 2 done"'
1240 IF (FNcmos(15) AND 1)=0 THEN PRINT "Your Master is configured NOTUBE, so"'"the Break test (3) does not apply.":PROCbrk("skipped: NOTUBE configured","","",""):CLS:PROCsummary:END
1250 PRINT "Test 3 is optional. It sets some memory"'"and asks you to press BREAK twice. The"'"Master may hang, with a black screen."'"Then switch it off and on: that is the"'"result, and nothing is harmed. Your"'"settings are not changed."'
1260 a$=FNyn("Run test 3? (Y/N)",2)
1270 IF a$="N" THEN PROCbrk("skipped: not wanted","","",""):CLS:PROCsummary:END
1280 PROCgo("A","","")
1290 END
1300 REM Fill &0C00-&0D9E in runs of six characters (48 bytes) of 0 then
1310 REM 1, phase k%, and wait for BREAK. On Beebium phase A passes the
1320 REM first probe (it reads &0D12, then &0D42), whichever Tube it tries.
1330 DEF PROCgo(p$,ra$,ba$)
1340 LOCAL k%
1350 rptr%=rbuf%
1360 PROCw("phase",p$):PROCw("result_a",ra$):PROCw("break_type_a",ba$)
1370 PROCsave("S.BRK")
1380 CLS:PRINT "Tube probe trials: Break test, ";p$;" of 2"'
1390 PRINT "Press SHIFT+BREAK now (BREAK alone if"'"you have BOOT configured)."'
1400 PRINT "If the screen then stays black for 5"'"seconds, the Master has hung. That is"'"a result, not a fault: switch it off"'"and on again. If still black, switch"'"off and on once more."'
1410 PRINT "If the trials do not come back by"'"themselves, type *DISC, RETURN, then"'"CHAIN";CHR$34;"TUBE";CHR$34;" and RETURN."
1420 IF p$="A" THEN k%=2 ELSE k%=8
1430 FOR A%=&C00 TO &D9E:?A%=-(((A%-&C00) DIV 8+k%) MOD 12>5):NEXT
1440 !&70=&42525054:?&8F=2
1450 REPEAT UNTIL FALSE
1500 DEF PROCintro
1510 LOCAL v%,e%,t%,i%,b%,a$
1520 A%=0:X%=1:v%=(USR&FFF4 AND &FF00) DIV 256
1530 e%=1:RESTORE 1700:FOR i%=0 TO 19:READ b%:IF ?(&E375+i%)<>b% THEN e%=0
1540 NEXT
1550 A%=&EA:X%=0:Y%=&FF:t%=(USR&FFF4 AND &FF00) DIV 256
1560 PRINT "Master 128 Tube probe trials"'"----------------------------"'
1570 IF v%<>3 THEN PRINT "This disc is for a Master 128 (MOS 3),"'"but this machine reports MOS type ";v%;".":?&8F=5:END
1580 IF t%<>0 THEN PRINT "A second processor is active. Switch"'"it off or take it out, then press"'"SHIFT+BREAK.":?&8F=5:END
1590 IF e%=0 THEN PRINT "This MOS's Tube probe (&E375) is not"'"MOS 3.20's. Carry on anyway."'
1600 PRINT "This disc measures what the Tube"'"addresses read with nothing fitted."'"Nothing may be plugged into the Tube"'"connector or fitted inside the case."'
1610 PRINT "It runs for about two minutes, then"'"may ask for BREAK twice. Results"'"are saved on this disc, so leave it"'"writable."'
1620 a$=FNyn("Is anything fitted to the Tube? (Y/N)",1)
1630 IF a$="Y" THEN PRINT '"Take it out first, then SHIFT+BREAK.":?&8F=5:END
1640 rptr%=rbuf%
1650 PROCw("mos_type",STR$v%):PROCw("probe_e375_as_3_20",STR$e%):PROCw("tube_flag",STR$t%)
1660 PROCw("cmos5",STR$FNcmos(5)):PROCw("cmos15",STR$FNcmos(15)):PROCw("cmos16",STR$FNcmos(16))
1670 IF e% THEN a$="as MOS 3.20" ELSE a$="DIFFERS"
1680 PROCw("show","MOS type "+STR$v%+", probe at &E375 "+a$)
1690 PROCw("show","CMOS 5="+FNh(FNcmos(5))+" 15="+FNh(FNcmos(15))+" 16="+FNh(FNcmos(16)))
1695 PROCsave("R.INFO"):ENDPROC
1700 DATA &A2,&01,&8E,&E0,&FE,&AD,&E0,&FE,&49,&01,&A2,&81,&8E,&E0,&FE,&2D,&E0,&FE,&6A,&60
1800 DEF PROCsummary
1810 PRINT "Master 128 Tube probe trials: results"
1820 PROCshow("R.INFO")
1830 PRINT "1. Empty Tube reads (ok = probe passes)":PROCshow("R.VAL")
1840 PRINT "2. MOS probe through the frame, of 320":PROCshow("R.PRB")
1850 PRINT "3. Break, workspace set to pass probe":PROCshow("R.BRK")
1860 PRINT "Photograph this screen, or send back"'"the disc image. Thank you.";
1870 ?&8F=4
1880 ENDPROC
