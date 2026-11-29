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
120 PROCgo("A",FNcmos(5),FNcmos(15),FNcmos(16),"","")
130 END
1000 REM Back from a SHIFT+BREAK of the Break test. The marker at &70
1010 REM survives a Break the machine came through; after a hang, the
1020 REM power cycle loses it.
1030 DEF PROCback
1040 LOCAL p$,r$,b%,c5%,c15%,c16%
1050 p$=FNget("S.BRK","phase")
1060 IF M%=&42525054 THEN r$="no hang" ELSE r$="HUNG"
1070 A%=&FD:X%=0:Y%=&FF:b%=(USR&FFF4 AND &FF00) DIV 256
1080 c5%=VAL FNget("S.BRK","c5"):c15%=VAL FNget("S.BRK","c15"):c16%=VAL FNget("S.BRK","c16")
1090 IF p$="A" THEN PROCgo("B",c5%,c15%,c16%,r$,STR$b%)
1100 PROCsetcmos(5,c5%):PROCsetcmos(15,c15%):PROCsetcmos(16,c16%)
1110 rptr%=rbuf%
1120 PROCw("break_a",FNget("S.BRK","result_a")):PROCw("break_type_a",FNget("S.BRK","break_type_a"))
1130 PROCw("break_b",r$):PROCw("break_type_b",STR$b%):PROCw("cmos_restored","1")
1140 PROCw("show","A: "+FNget("S.BRK","result_a")+"    B: "+r$)
1150 PROCsave("R.BRK")
1160 *DELETE S.BRK
1170 ENDPROC
1200 REM Set the CMOS, fill &0C00-&0D9E in runs of six characters (48
1210 REM bytes) of 0 then 1, phase k%, and wait for SHIFT+BREAK. On
1220 REM Beebium phase A passes the internal probe (&0D12, then &0D42).
1230 DEF PROCgo(p$,c5%,c15%,c16%,ra$,ba$)
1240 LOCAL k%
1250 rptr%=rbuf%
1260 PROCw("phase",p$):PROCw("c5",STR$c5%):PROCw("c15",STR$c15%):PROCw("c16",STR$c16%)
1270 PROCw("result_a",ra$):PROCw("break_type_a",ba$)
1280 PROCsave("S.BRK")
1290 PROCsetcmos(5,(c5% AND &F0) OR 9):PROCsetcmos(15,c15% OR 1):PROCsetcmos(16,c16% AND &EB)
1300 CLS:PRINT "Tube probe trials: Break test, ";p$;" of 2"'
1310 PRINT "Your CMOS settings are saved on the"'"disc and put back at the end. For now"'"they are TUBE, INTUBE, DFS, NOBOOT."'
1320 PRINT "Press SHIFT+BREAK now."'
1330 PRINT "If the screen then stays black for 5"'"seconds, the Master has hung. That is"'"a result, not a fault: switch it off"'"and on again, then press SHIFT+BREAK."'"If it is still black, switch it off"'"and on once more."
1340 IF p$="A" THEN k%=2 ELSE k%=8
1350 FOR A%=&C00 TO &D9E:?A%=-(((A%-&C00) DIV 8+k%) MOD 12>5):NEXT
1360 !&70=&42525054:?&8F=2
1370 REPEAT UNTIL FALSE
1400 DEF PROCintro
1410 LOCAL v%,e%,t%,i%,b%,a$
1420 A%=0:X%=1:v%=(USR&FFF4 AND &FF00) DIV 256
1430 e%=1:RESTORE 1600:FOR i%=0 TO 19:READ b%:IF ?(&E375+i%)<>b% THEN e%=0
1440 NEXT
1450 A%=&EA:X%=0:Y%=&FF:t%=(USR&FFF4 AND &FF00) DIV 256
1460 PRINT "Master 128 Tube probe trials"'"----------------------------"'
1470 IF v%<>3 THEN PRINT "This disc is for a Master 128 (MOS 3),"'"but this machine reports MOS type ";v%;".":?&8F=5:END
1480 IF t%<>0 THEN PRINT "A second processor is active. Switch"'"it off or take it out, then press"'"SHIFT+BREAK.":?&8F=5:END
1490 IF e%=0 THEN PRINT "This MOS's Tube probe (&E375) is not"'"MOS 3.20's. Carry on anyway."'
1500 PRINT "This disc measures what the Tube"'"addresses read with nothing fitted."'"Nothing may be plugged into the Tube"'"connector or fitted inside the case."'
1510 PRINT "It runs for about two minutes, then"'"asks for SHIFT+BREAK twice. Results"'"are saved on this disc, so leave it"'"writable."'
1520 a$=FNyn("Is anything fitted to the Tube? (Y/N)",1)
1530 IF a$="Y" THEN PRINT '"Take it out first, then SHIFT+BREAK.":?&8F=5:END
1540 rptr%=rbuf%
1550 PROCw("mos_type",STR$v%):PROCw("probe_e375_as_3_20",STR$e%):PROCw("tube_flag",STR$t%)
1560 PROCw("cmos5",STR$FNcmos(5)):PROCw("cmos15",STR$FNcmos(15)):PROCw("cmos16",STR$FNcmos(16))
1570 IF e% THEN a$="as MOS 3.20" ELSE a$="DIFFERS"
1580 PROCw("show","MOS type "+STR$v%+", probe at &E375 "+a$)
1590 PROCw("show","CMOS 5="+FNh(FNcmos(5))+" 15="+FNh(FNcmos(15))+" 16="+FNh(FNcmos(16)))
1595 PROCsave("R.INFO"):ENDPROC
1600 DATA &A2,&01,&8E,&E0,&FE,&AD,&E0,&FE,&49,&01,&A2,&81,&8E,&E0,&FE,&2D,&E0,&FE,&6A,&60
1700 DEF PROCsummary
1710 PRINT "Master 128 Tube probe trials: results"
1720 PROCshow("R.INFO")
1730 PRINT "1. Empty Tube reads (ok = probe passes)":PROCshow("R.VAL")
1740 PRINT "2. MOS probe through the frame, of 320":PROCshow("R.PRB")
1750 PRINT "3. Break, workspace set to pass probe":PROCshow("R.BRK")
1760 PRINT "Photograph this screen, or send back"'"the disc image. CMOS settings restored.";
1770 ?&8F=4
1780 ENDPROC
