# Appendix A - *FX/OSBYTE call index

Appendix A – *FX/OSBYTE call index
              brief description                 dec. hex.

*CODE         perform *CODE                     136 88

*MOTOR        perform *MOTOR                    137 89

*OPT          perform *OPT                      139 8B

*ROM          perform *ROM                      141 8D

*TAPE         perform *TAPE                     140 8C

*TV           perform *TV                       144 90

ADC           select channels sampled           16 10
              force ADC conversion              17 11
              read ADC channel                  128 80
              read current ADC channel          188 BC
              read/write max channel number     189 BD
              read ADC conversion type          190 BE

BELL/ctrl G   read/write BELL channel number    211 D3
              read/write BELL envelope number   212 D4
              read/write BELL frequency         213 D5
              read/write BELL duration          214 D6

BREAK/reset   read/write ESCAPE, BREAK effect   200 C8
              read/write message + !BOOT opts   215 D7
              read/write BREAK intercept code   247 F7
              +                                 248 F8
              +                                 249 F9
              read/write last BREAK type        253 FD
              read/write start up options       255 FF

                            449
          brief description                    dec. hex.

buffer    flush selected class                 15 0F
          flush particular buffer              21 15
          get buffer status                    128 80
          insert value into buffer             138 8A
          get character from buffer            145 91
          examine buffer status                152 98
          insert character into input buffer   153 99

bus       read from FRED                       146 92
          write to FRED                        147 93
          read from JIM                        148 94
          write to JIM                         149 95
          read from SHEILA                     150 96
          write to SHEILA                      151 97

cursor    enable cursor editing                4 04
          read text cursor position            134 86
          read character at cursor             135 87
          read/write cursor editing state      237 ED

Econet    read/write net keyboard disable      201 C9
          read/write OS call intercept         206 CE
          read/write OSRDCH intercept          207 CF
          read/write OSWRCH intercept          208 D0

ESCAPE    clear ESCAPE condition               124 7C
          set ESCAPE condition                 125 7D
          acknowledge ESCAPE                   126 7E
          read/write ESCAPE, BREAK effect      200 C8
          read/write ESCAPE key value          220 DC
          read/write ESCAPE key status         229 E5
          read/write ESCAPE effects flag       230 E6

events    disable event                        13 0D
          enable event                         14 0E

explode   character definition RAM             20 14
          read/write explosion state           182 B6

                       450
           brief description                 dec. hex.

files      close EXEC or SPOOL files         119 77
           check for EOF of open file        127 7F
           fast Tube BPUT                    157 9D
           read/write CFS timeout counter    176 B0
           *TAPE/*ROM switch                 183 B7
           read/write EXEC file handle       198 C6
           read/write SPOOL file handle      199 C7

flashing   flashing colour mark duration     9 09
           flashing colour space duration    10 0A
           read/write flash counter          193 C1
           read/write mark period count      194 C2
           read/write space period count     195 C3

input      select input stream               2 02
           read/write input source           177 B1

keyboard   auto-repeat delay                 11 0B
           auto-repeat rate                  12 0C
           reflect keyboard status in LEDs   118 76
           write current keys pressed        120 78
           perform keyboard scan             121 79
           perform keyboard scan from 16     122 7A
           read key with time limit          129 81
           read key translate address        172 AC
           +                                 173 AD
           read/write keyboard semaphore     178 B2
           read/write auto-repeat delay      196 C4
           read/write auto-repeat period     197 C5
           read/write net keyboard disable   201 C9
           read/write keyboard status        202 CA
           read/write TAB key value          219 DB
           read/write ESCAPE key value       220 DC

                       451
            brief description                 dec. hex.

memory      character definition RAM          20 14
            read high order address           130 82
            read top of OS RAM (OSHWM)        131 83
            read bottom of display (HIMEM)    132 84
            read hypothetical HIMEM           133 85
            read/write primary OSHWM          179 B3
            read/write current OSHWM          180 B4
            read/write font explosion state   182 B6
            read/write ESCAPE, BREAK effect   200 C8
            read/write location &280          240 F0
            read/write user OSBYTE location   241 F1
            read/write location &28A          250 FA
            read/write location &28B          251 FB
            read/write available RAM          254 FE

O.S.        version number                    0 00
            read machine type                 129 81
            read address of OS variables      166 A6
            +                                 167 A7

output      select output stream              3 03
            read/write output status          236 EC

paged ROM   enter language ROM                142 8E
            issue ROM service request         143 8F
            read address of ROM pointers      168 A8
            +                                 169 A9
            read address of ROM information   170 AA
            +                                 171 AB
            read ROM active at last BRK       186 BA
            BASIC ROM number                  187 BB
            read/write current language ROM   252 FC

printer     printer destination               5 05
            set printer character ignored     6 06
            printer driver going dormant      123 7B
            read/write printer destination    245 F5
            read/write character ignored      246 F6

                        452
            brief description                   dec. hex.

RS423       RX baud rate                        7 07
            TX baud rate                        8 08
            read/write RS423 mode               181 B5
            read/write RS423 use flag           191 BF
            read RS423 control flag             192 C0
            read/write RS423 handshake          203 CB
            read/write input suppression flag   204 CC
            read/write RS423/cassete select     205 CD

serial      read/write 6850 control register    156 9C
            read/write IRQ mask, 6850           232 E8
            read RAM copy of serial ULA reg.    242 F2

soft keys   disable cursor editing              4 04
            reset soft keys                     18 12
            read/write key string length        216 D8
            read/write &C0 to &CF status        221 DD
            read/write &D0 to &DF status        222 DE
            read/write &E0 to &EF status        223 DF
            read/write &F0 to &FF status        224 E0
            read/write function key status      225 E1
            read/write SHIFT fn key status      226 E2
            read/write CTRL fn key status       227 E3
            read/write CTRL+SHIFT fn status     228 E4
            read/write consistency flag         244 F4

sound       read/write sound suppression        210 D2

speech      read from speech processor          158 9E
            write to speech processor           159 9F
            read/write speech suppression       209 D1
            read speech presence                235 EB

timer       read/write timer switch state       243 F3

Tube        fast Tube BPUT                      157 9D
            read Tube presence                  234 EA

                        453
                brief description                 dec. hex.

user            user OSBYTE call                  1 01
                read/write user OSBYTE location   241 F1

vertical sync   wait for vertical sync            19 13

VDU             read VDU status                   117 75
                read VDU variable value           160 A0
                read address of VDU variables     174 AE
                +                                 175 AF
                read/write VDU queue length       218 DA

VIA/6522        read/write IRQ mask, user VIA     231 E7
                read/write IRQ mask, system VIA   233 E9

video           flashing colour mark duration     9 09
                flashing colour space duration    10 0A
                wait for vertical sync            19 13
                write to ULA control register     154 9A
                write to ULA palette register     155 9B
                read RAM copy of ULA ctrl reg.    184 B8
                read RAM copy of ULA palette reg. 185 B9
                read/write flash counter          193 C1
                read/write mark period count      194 C2
                read/write space period count     195 C3
                read/write lines from page halt   217 D9

                             454
