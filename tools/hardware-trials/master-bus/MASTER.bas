10 REM Master 128 bus and paging trials: the program the disc starts
20 REM See README.md beside this file. Nothing on this disc writes the
30 REM CMOS; *FX114,1 (non-shadow modes) lasts until the next Break.
40 ON ERROR PROCerr
50 *FX114,1
60 MODE 7:?&8F=0:?&8E=0
70 DIM rbuf% 700:rptr%=rbuf%
80 IF NOT FNexists("R.INFO") THEN PROCintro
90 IF NOT FNexists("R.SPD") THEN CHAIN "T1"
100 IF NOT FNexists("R.RBK") THEN CHAIN "T2"
110 IF NOT FNexists("R.SHD") THEN CHAIN "T3"
115 IF NOT FNexists("R.IRQ") THEN CHAIN "T4"
120 PROCsummary
130 END
1000 DEF PROCintro
1010 LOCAL v%,t%,s%,a$
1020 A%=0:X%=1:v%=(USR&FFF4 AND &FF00) DIV 256
1030 A%=&EA:X%=0:Y%=&FF:t%=(USR&FFF4 AND &FF00) DIV 256
1040 PRINT "Master 128 bus and paging trials"'"--------------------------------"'
1050 IF v%<>3 THEN PRINT "This disc is for a Master 128 (MOS 3),"'"but this machine reports MOS type ";v%;".":?&8F=5:END
1060 IF t%<>0 THEN PRINT "A second processor is active. Switch"'"it off (*CONFIGURE NOTUBE, then"'"CTRL+BREAK) or take it out, then"'"SHIFT+BREAK.":?&8F=5:END
1070 PRINT "This disc times and reads the Master's"'"I/O and paging registers. It changes"'"no settings, and takes about three"'"minutes. The screen fills with"'"patterns while it runs."'
1080 PRINT "Results are saved on this disc, so"'"leave it writable."'
1090 a$=FNyn("Is anything plugged into a cartridge"+CHR$13+CHR$10+"socket or the 1 MHz bus? (Y/N)",1)
1100 PRINT '"Reading the MOS..."
1110 FOR A%=&E000 TO &FBFF:s%=s%+?A%:NEXT
1120 rptr%=rbuf%
1130 PROCw("mos_type",STR$v%):PROCw("mos_sum_e000_fbff",STR$s%)
1140 PROCw("acccon",STR$?&FE34):PROCw("romsel",STR$?&FE30):PROCw("romsel_copy",STR$?&F4)
1150 PROCw("cartridge_or_1mhz_bus",a$)
1160 PROCw("show","MOS &"+STR$~s%+" ACCCON "+FNh(?&FE34)+" cart/1MHz "+a$)
1170 PROCsave("R.INFO"):ENDPROC
1800 DEF PROCsummary
1810 PRINT "Master 128 bus and paging trials"
1820 PROCshow("R.INFO")
1830 PRINT "1. Bus speeds (vs Beebium)":PROCshow("R.SPD")
1840 PRINT "2. Read-back and decode":PROCshow("R.RBK")
1850 PRINT "3. Shadow window (M main, L LYNNE)":PROCshow("R.SHD")
1855 PRINT "4. IRQ entry timing":PROCshow("R.IRQ")
1860 PRINT "Photograph this screen, or send back"'"the disc image. Thank you.";
1870 ?&8F=4
1880 ENDPROC
