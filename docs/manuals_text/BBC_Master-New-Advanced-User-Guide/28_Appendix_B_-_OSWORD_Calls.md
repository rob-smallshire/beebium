# Appendix B - OSWORD Calls

Appendix B - OSWORD Call Summary
dec. hex.   function                                                                       page

0     &00   Read line from currently selected input stream ...............106
1     &01   Read system clock ................................................................352
2     &02   Write system clock ...............................................................352
3     &03   Read interval timer ..............................................................352
4     &04   Write interval timer ..............................................................352
5     &05   Read byte of I/O processor memory .................................347
6     &06   Write byte of I/O processor memory ................................347
7     &07   Perform a SOUND command .............................................372
8     &08   Define an ENVELOPE .........................................................372
9     &09   Read pixel value ...................................................................175
10    &0A   Read character definition ....................................................171
11    &0B   Read palette value for a given logical colour ....................178
12    &0C   Write palette value for a given logical colour ...................177
13    &0D   Read previous and current graphics cursor position .......175
14    &0E   Read real time clock .............................................................353
15    &0F   Write real time clock ............................................................355

122   &7A   Issue Telesoftware command
125   &7D   Read disc cycle number
126   &7E   Read disc/directory size
127   &7F   Issue FDC command
128   &80   Issue IEEE command

255   &FF   Read/write I/O processor memory (Z80) .........................349

                                           439
*CODE, 425                                  BEQ, 39
*FX calls: OSBYTE, 110                      Bidirectional, 430
*LINE, 426                                  binary coded decimal, 17
*ROM data format, 317                       Bit of memory, 430
*TV command., 184                           BIT, 40
1MHz bus, 402                               BMI, 41
1MHz bus/cartridge selection, 413           BNE, 42
2’s Complement, 15                          BPL, 43
65c12: addressing modes, 25, 27             BRA, 44
    BCD, 18                                 Branch always, 44
100Hz paged ROM polling system, 325         Branch if negative flag set, 41
1770 Control Registers, 272                 Branch if overflow clear, 46
6502 second processor, 331                  Branch if overflow set, 47
6522 IRQ bit mask OSBYTE, 130, 131          Branch on bit reset, 35
6522 VIAs, 380                              Branch on bit set, 36
6845 CRTC, 188                              Branch on carry clear, 37
6850 control register, 244                  Branch on carry set, 38
6850 IRQ bit mask OSBYTE, 131               Branch on positive result, 43
32016 second processor, 350                 Branch on result not zero, 42
76489 sound chip, 375                       Branch on result zero, 39
Absolute addressing, 20                     Break flag - B, 29
Absolute,X or Y addressing, 22              BREAK, 419
ACCCON, 162                                 BRK, 12, 45
Accumulator - A, 28                             associated OS calls, 132
Accumulator addressing, 19                      ERK vector, 132
Active low, 430                                 example BRK handling routine, 133
ADC system, 365                                 interrupt handling, 125
ADC, 32                                     BRKV (&202), 132
    conversion complete event, 120          Buffer, 430
ADC, 430                                    Buffers control and management, 136
Add with Carry, 32                          buffers: example program, 139
Address bus, 430                                id numbers, 136
Addressing Modes, 19                            using the buffer vectors, 138
Analogue to digital converter, 365, 430     BVC, 46
AND, 33                                     BVS, 47
Animation, 202                              Byte of memory, 430
Arithmetic Shift Left, 34                   CALL, 12
ASCII character values, 165                 Carry flag - C, 28
ASL, 34                                     Cartridge Interface, 413
assembler, 6                                Casette/RS423 selection, 246
    BRK handling, 12                        Cassette system interrupt use, 126
    CALL and USR, 12                        Character input, 105
    conditional assembly + macros, 13       Character output, 103
    delimiters, 7                           Character set, 165
    EQUates, 10                             Characters, user defined, 171
    labels, 10                              CLC, 48
    location counter (P%), 9                CLD, 49
    mnemonics, 29                           Clear carry flag, 48
    option, 8                               Clear decimal flag, 49
    two pass, 10                            Clear interrupt disable flag, 50
    zero page, 14                           Clear memory, 51, 91
Asynchronous, 430                           Clear the overflow flag, 52
BASIC ROM number, 324                       CLI, 50
Baud rate setting, 242                      Clocks, 352
Baud rate, 430                              CLR, 51
BBR**, 35                                   CLV, 52
BBS**, 36                                   CMOS RAM, 352
BCC, 37                                     CMOS RAM/EEPROM, 356
BCD, 17                                     CMOS Real Time Clock, 353
    65C12, 18                               CMOS, 430
BCS, 38                                     CMP, 53

                                          440
CNPV, 137                                Flush specific buffer OSBYTE, 143
Colours: logical & actual, 207           Forced interrupt, 45
Compare memory and accumulator, 53       FRED, 153
Compare memory with X register, 55       FRED, 403
Compare memory with Y register, 56       Function keys, 225
Conditional assembly, 13                 FX command: OSBYTE, 110
Converting files to *ROM format, 314     Get character from buffer OSBYTE, 145
Count/purge buffer vector, 137           graphics cursor position, 175
country code, 428                        GSINIT, 107
CP/M disc format, 349                    GSREAD, 108
CPU, 430                                 Handshaking, 431
CPX, 55                                  High, 431
CPY, 56                                  I/O routines, 103
CTRL G, 374                              Immediate addressing, 19
Cursor width control, 206                Implicit addressing, 19
cursor editing, 225                      INC/A, 61
Cursor, 195                              Increment memory by one, 61
Data bus, 430                            Increment X register by one, 62
DEC/A*, 57                               Increment Y register by one, 63
Decimal mode flag - D, 29                Indexed addressing, 22
Decrement memory by one, 57              Indirect addressing, 21
Decrement the Y register by one, 59      INKEY, 221
Decrement X register by one, 58          Input stream selection, 241
DEX, 58                                  input buffer: buffer full event, 120
DEY, 59                                      character entry event, 120
EEPROM, 430                                  insert character OSBYTE, 146
Electron external sound, 375             input stream, 105
Electron firm keys, 231, 292             Insert value into buffer OSBYTE, 144
Electron ULA IRQ mask OSBYTE, 132        insert value into buffer vector, 136
ENVELOPE command, 372                    Installing ROMs in the B Plus, 289
EOR, 60                                  Installing ROMs in the Master 128, 290
EPROM, 430                               Installing ROMs in the Master Compact, 291
ESCAPE character setting, 232            Installing ROMs in the model B, 288
ESCAPE, 419                              INSV, 136
escape: escape detected event, 121       Intercepting interrupts, 129
    related OS calls, 147                Interlace, 193
Events and second processors, 333        Interrupt disable - I, 28
Events, 119                              Interrupt Request Vector, 129
    enable/disable OSBYTEs, 121          Interrupts and second processors, 335
    event generation call, 113           Interrupts, 124
    event vector, EVNTV, 119                 interrupt interception, 129
    example program, 122                     OS interrupt handling routine, 125
EVNTV, 113, 119                          Interval timer, 352
Examine buffer status OSBYTE, 145        interval timer: event, 120
Exclusive OR, 60                         INX, 62
Exploding character definitions, 171     INY, 63
Extended Vectors, 312                    IRQ1V (&204), 125
File handle, 431                         IRQ1V, 129
Filing System Calls, 112                 IRQ2V, 129
Filing system: RAM control, 164          JIM, 153
Filing systems, 250                      JIM, 403
    *ROM, 264                            JMP, 64
    cassette, 261                        joystick, 365, 371
    disc, 264                            JSR, 65
    IEEE488, 269                         Jump to new location, 64
    network, 268                         Jump to subroutine, 65
    telesoft, 269                        Key values, 219
Firm keys on Electron, 231               Keyboard scan, 221
Firm keys, 431                           keyboard auto-repeat delay, 224
flashing colours, 178                    keyboard disable, 228
Floppy Disc Hardware, 270                Language ROMs, 291

                                       441
language ROM number, 324                          &0A set flash space duration, 179
Languages in ROM, 284                             &0B set keyboard auto-repeat delay, 224
LDA, 66                                           &0C set keyboard auto-repeat rate, 224
LDX, 67                                           &0D disable events, 121
LDY, 68                                           &0E enable events, 121
LED, 431                                          &0F flush selected buffer(s), 143
Light pens, 196                                   &10 select ADC channel, 366
Load accumulator from memory, 66                  &11 force ADC conversion, 367
Load X register from memory, 67                   &12 reset function keys, 227
Load Y register from memory, 68                   &13 wait for vertical sync., 182
Logical AND, 33                                   &14 explode character definition RAM, 172
Logical shift right, 69                           &14 restore default font definitions, 172
Low, 431                                          &15 flush specific buffer, 143
LSR, 69                                           &16 increment polling semaphore, 325
Machine Code Arithmetic, 15                       &17 decrement polling semaphore, 325
Machine operating system, 431                     &18 select external sound (Electron), 375
machine code, 3                                   &19 restore default font definitions, 173
Macros, 13                                        &44 Test for sideways RAM, 159
Maskable Interrupts, 125                          &54 sideways RAM allocation, 160
memory, 155                                       &6B select 1MHz bus/cartridge, 413
   access control register, 162                   &6C direct screen memory for access, 157
   calls concerning memory use, 157               &6D make temporary fs permanent, 260
   OS allocation + use, 114                       &70 select memory for VDU, 158
   shadow, 158                                    &71 select memory for display, 158
Mnemonic, 431                                     &72 write shadow memory use, 159
mnemonic, 30                                      &73 blank or restore palette (Electron), 181
MOS, 431                                          &74 reset sound system (Electron), 375
Negative flag - N, 29                             &75 read VDU status, 176
network: error event, 121                         &76 make LEDs show keyboard status, 228
Nibble of memory, 431                             &77 close *SPOOL/*EXEC files, 257
NMI, 125                                          &78 write current keys pressed, 222
No operation, 70                                  &79 keyboard scan, 221
Non Maskable Interrupts, 125                      &7A keyboard scan from &10, 222
Non-vectored OSRDCH, 106                          &7B printer driver going dormant, 425
Non-vectored OSWRCH, 103                          &7C clear ESCAPE condition, 147
NOP, 70                                           &7D set ESCAPE condition, 147
Opcode, 431                                       &7E clear ESCAPE + effects, 147
Open collector, 431                               &7F check for EOF, 258
Operating System Calls, 102                       &80 read ADC channel, 365
Operating system, 431                             &80 read buffer status, 143
operating system: use of memory, 114              &81 read key with time limit, 221
   zero page use, 114                             &81 read machine type, 428
OR memory with accumulator, 71                    &82 read high order address, 257
ORA, 71                                           &83 read OSHWM, 117
OS startup message, 420                           &84 return HIMEM, 157
OS version, 427                                   &85 return HIMEM for a given mode, 157
OS, 431                                           &86 read input cursor position, 175
OSASCI, 104                                       &86 read output cursor position, 174
OSBYTE, 109                                       &87 read chr and screen mode, 174
   &00 identify OS version number, 427            &88 *CODE, 425
   &01 set user flag, 429                         &89 *MOTOR, 262
   &02 select input stream, 105                   &8A insert value into buffer, 144
   &02 select input stream, 241                   &8B *OPT, 258
   &03 select output stream, 108                  &8C *TAPE, 262
   &03 select output stream, 241                  &8D *ROM, 264
   &04 enable/disable cursor editing, 225         &8E select language ROM, 322
   &05 select printer destination, 422            &8F issue ROM service call, 322
   &06 set printer ignore character, 423          &90 *TV command, 184
   &07 set receive baud rate, 242                 &91 get character from buffer, 145
   &08 set transmit baud rate, 242                &92 read from FRED, 403
   &09 set flash mark duration, 178               &93 write to FRED, 403

                                            442
&94 read from JIM, 403                             &CE-&D0
&95 write to JIM, 403                              &D1 r/w speech suppression flag, 373
&96 read from SHEILA, 403                          &D2 r/w sound suppression flag, 373
&97 write to SHEILA, 403                           &D3 set BELL channel, 374
&98 examine buffer status, 145                     &D4 set BELL amplitude/envelope, 374
&99 put character into input buffer, 146           &D5 set BELL frequency, 374
&9A reset flash cycle (Electron), 180              &D6 set BELL duration, 374
&9A write video ULA & OS copy (B/M), 180           &D7 r/w OS startup message suppression, 419
&9B write ULA palette & OS copy, 181               &D8 r/w soft key string length, 227
&9C r/w 6850 control register, 244                 &D9 r/w lines since page halt, 176
&9D fast tube BPUT, 254                            &DA r/w VDU queue, 168
&9E read from speech processor, 374                &DB r/w TAB key character, 231
&9F write to speech processor, 374                 &DC r/w ESCAPE character, 148
&A0 read VDU variable value, 183                   &DC r/w ESCAPE character, 232
&A1 read CMOS RAM/EEPROM, 356                      &DD r/w chrs. &C0-F status, 226
&A2 write to CMOS RAM/EEPROM, 358                  &DE r/w chrs. &D0-F status, 226
&A4 check for 6502 code, 326                       &DF r/w chrs. &E0-F status, 226
&A6-&A7 r/w address of OS variables, 118           &E0 r/w chrs. &F0-F status, 226
&A8 read lo address ROM pointer table, 323         &E1 r/w fn. key status, 226
&A9 read hi address ROM pointer table, 323         &E2 r/w shift + fn. key status, 226
&AA read lo address ROM info table, 323            &E3 r/w ctrl + fn. key status, 226
&AB read hi address ROM info table, 323            &E4 r/w ctrl+shift+fn. key status, 226
&AC read key translation table lo addr., 223       &E5 r/w ESCAPE key status, 148
&AD read key translation hi address, 223           &E6 r/w ESCAPE effects, 149
&AE read VDU variables lo address, 183             &E7 r/w user via IRQ bit mask, 130
&AF read VDU variables hi address, 183             &E8 r/w 6850 IRQ bit mask, 131
&B0 r/w CFS timeout counter, 249                   &E8 r/w 6850 IRQ mask, 247
&B1 read input source, 105                         &E8 r/w ext. sound semaphore (Electron), 375
&B2 r/w keyboard semaphore, 230                    &E9 r/w system via IRQ mask, 131
&B3 read/write primary OSHWM, 117                  &EA r/w Tube flag, 347
&B4 read/write OSHWM, 117                          &EB test presence of speech processor, 373
&B5 r/w RS423 mode, 243                            &EC r/w output stream flag, 109
&B6 read character explosion state, 173            &EC select output stream, 242
&B7 CFS/RFS switch, 263                            &ED r/w cursor editing status, 225
&B8 read ULA control OS copy, 182                  &EE set base for numeric keypad, 230
&B9 r/w polling semaphore, 326                     &F0 read country code, 428
&B9 read ULA palette OS copy, 182                  &F1 r/w user flag, 429
&BA read active ROM at last BRK, 135               &F2 read serial ULA OS copy, 247
&BB read BASIC ROM number, 324                     &F3 read timer state, 353
&BC read current ADC channel, 367                  &F4 r/w soft key consistency flag, 227
&BD read maximum ADC channel, 367                  &F5 r/w printer destination, 422
&BE r/w ADC conversion type, 368                   &F6 r/w printer ignore character, 423
&BF r/w RS423 use flag, 244                        &F7 r/w reset intercept code, 420
&C0 read 6850 OS copy, 245                         &F8 r/w reset intercept code, 420
&C1 r/w flash counter, 180                         &F9 r/w reset intercept code, 420
&C2 r/w flash mark duration, 179                   &FA r/w flag used by osbyte &70, 158
&C3 r/w flash space duration, 179                  &FB r/w flag used by osbyte &FB, 159
&C4 r/w keyboard auto-repeat delay, 224            &FC read language ROM number, 324
&C5 r/w keyboard auto-repeat rate, 225             &FD read last BREAK type, 420
&C6 r/w *EXEC file handle, 258                     &FE r/w shift key effect, 230
&C7 r/w *SPOOL file handle, 258                    &FE RAM size, 160
&C8 r/w ESCAPE+BREAK effects, 419                  &FF r/w start-up option byte, 421
&C8 r/w ESCAPE/BREAK effect, 148                   r/w OS call interception status, 118
&C9 r/w keyboard disable, 228                      unknown, 111
&CA r/w keyboard status, 229                     OSCLI, 112
&CB r/w Electron IRQ bit mask, 132               OSEVEN, 113, 122
&CB r/w RS423 handshake level, 246               OSNEWL, 104
&CC r/w firm key pointer (Electron), 231         OSRDCH, 105
&CC r/w RS423 input suppression flag, 246        OSRDRM, 113
&CD r/w firm key string len. (Electron), 231     OSRDRM, 321
&CD r/w RS423/cassette flag, 246                 OSRDSC, 113

                                               443
OSWORD, 109                                      Read line from input OSWORD, 106
   &00 read string, 106                          Relative addressing, 24
   &01 read system clock, 352                    Remove value from buffer vector, 137
   &02 write system clock, 352                   REMV, 137
   &03 read interval timer, 352                  Return from interrupt, 82
   &04 write interval timer, 352                 Return from subroutine, 83
   &05 read i/o processor memory, 347            ROL, 80
   &06 write i/o processor memory, 347           Rollover, 432
   &07 SOUND command, 372                        ROM paging register, 161
   &08 ENVELOPE command, 372                     ROM, 432
   &09 read pixel value, 175                     ROM/RAM installation, 287
   &0A read character definition, 171            ROR, 81
   &0B read palette, 178                         Rotate one bit left, 80
   &0C write palette, 177                        Rotate one bit right, 81
   &0D read previous graphics position, 175      RS232, 233
   &0E read real time clock, 353                 RS423 handshake level, 246
   &0F write real time clock, 355                RS423 system interrupt use, 126
OSWRCH, 103                                      RS423/cassette selection, 246
OSWRSC, 113                                      RS423: error event, 121
Output stream selection, 241                     RTI, 82
output buffer: buffer empty event, 120           RTS, 83
output stream, 108                               SBC, 84
Overflow flag - V, 29                            Screen mode memory maps, 210
Page, 431                                        Screen state, reading, 174
Paged ROMs, 283                                  screen format, 189
Paged ROMs: hardware control, 161                Scrolling with hardware, 200
palette, 177, 207                                SEC, 85
PANDORA, 351                                     Second processors, 327
PANOS operating system, 351                      SED, 86
Parallel, 431                                    SEI, 87
PHA, 72                                          Select 1MHz bus/cartridge, 413
PHP, 73                                          Select input stream, 241
PHX, 74                                          Select output stream, 241
PHY, 75                                          Serial system interrupts, 126
PLA, 76                                          serial port, 240
PLOT numbers, 169                                Serial, 432
PEP, 77                                          Service ROM example, 305
PLX, 78                                          Service ROMs, 294
PLY, 79                                          Set carry flag, 85
Polling, 432                                     Set decimal mode, 86
Post-indexed indirect addressing, 24             Set interrupt disable flag, 87
Pre-indexed absolute indirect addressing, 25     Shadow RAM, 163
Pre-indexed indirect addressing, 23              shadow memory for display OSBYTE, 158
Printer driver going dormant, 425                SHEILA, 152
Printer ignore character, 423                    SHEILA, 403
Printer OS calls, 422                            Sideways scrolling, 201
Printer VIA, 381                                 sideways RAM: allocation, 160
program counter: 6502, 29                            test for OSBYTE, 159
Pull accumulator off stack, 76                   Soft keys, 227
Pull status register off stack, 77               Sound, 372
Pull X from stack, 78                                76489 chip, 375
Pull Y from stack, 79                            Speech processor, 379
Push accumulator onto stack, 72                  Speech, 372
Push status register onto stack, 73              STA, 88
Push X register onto stack, 74                   Stack Pointer - SP, 29
Push Y register onto stack, 75                   Stack, 432
RAM Access Control, 161                          Status Register, 28
RAM, 432                                         Store accumulator, 88
RAM: size (BBC model A or B), 160                Store X, 89
Read buffer status OSBYTE, 143                   Store Y, 90
Read character from, 108                         string input, 107

                                               444
STX, 89                                    addressing modes, 22, 26
STY, 90                                    OS allocations, 114
STZ, 91
Subtract memory from, 84
System clock, 352
System VIA interrupts, 127
System VIA, 384
TAB character setting, 231
TAX, 92
TAY, 93
Teletext, 205
Test and reset bits, 94
Test and set bits, 95
Test memory bits, 40
Transfer A to X, 92
Transfer A to Y, 93
Transfer S to X, 96
Transfer X to A, 97
Transfer X to S, 98
Transfer Y to A, 99
Transistor transistor logic, 432
TRB, 94
TSB, 95
TSX, 96
TTL, 432
Tube™, 327
TXA, 97
TXS, 98
TYA, 99
ULA, 432
Unknown OSWORD, 111
Unknown OSBYTE calls, 111
Unused flag, 29
UPTV, 424
User defined characters, 171
User event, 121
User print vector, 424
User VIA interrupts, 129
User VIA, 381
user flag, 429
user vector (USERV), 425
USERV, 426
USERV: unknown OSWORDs, 111
USR, 12
VDU code table, 166
VDU extension vector, 170
VDU23 expansion, 168
VDUV, 170
Versatile Interface Adapters), 380
vertical sync: event, 120
Video hardware, 187
Video memory use, 184
video system, 165
Word of memory, 432
X Index Register - X, 28
Y Index Register - Y, 28
Z80 OSWORD call, 349
Zero flag - Z, 28
Zero page indirect addressing, 26
Zero page,X addressing, 22
zero page, 14, 20

                                     445
Programs Disc
A disc image of programs from the New Advanced User Guide is available
on the StarDot forums. The disc contains copies of all the programs from
the book to save a considerable amount of typing.

Visit the StarDot forum thread at:

https://stardot.org.uk/forums/viewtopic.php?f=42&t=17243

                                     446
THE NEW ADVANCED USER GUIDE
for BBC Master, Compact, B, B+ & Electron

This is the authoritative guide to the Acorn-BBC range of computers
including the Master 128, Master Compact, BBC model B, B Plus and
Electron. Following the original best-selling Advanced User Guide
for the BBC Micro, this thoroughly revised and updated book
provides users with an invaluable reference guide covering all
aspects of the system hardware and software including:

   • The BASIC assembler
   • A full 65C02 reference section
   • ALL the *FX/OSBYTE calls
   • Implementing paged ROM software
   • Using events, interrupts & buffers
   • Programming the video circuitry
   • Shadow RAM control
   • Video and serial ULAs described
   • Analogue port and Master Compact analogue emulator
   • Using the Tube™ and second processors
   • Master CMOS RAM/Real Time Clock
   • Master Compact EEPROM
   • Programming the 1770 disc controller

Example programs include:
  • Expanded printer buffer paged ROM
  • Rapid data transfer across the Tube™ paged ROM
  • Using the real time clock alarm interrupt
  • Reading IBM PC format discs using the 1770 disc controller

Hardware examples include:
  • Constructing and using a light pen
  • Using the cartridge interfaces
  • Interfacing with the 1MHz bus and User port

Adrian Dickens and Mark Holmes are both respected authorities on
the BBC Micro and between them have extensive experience of
using, programming and writing about the BBC Micro in all its forms.
The book is liberally sprinkled with examples and ideas for extracting
the most from this range of computers. No serious programmer of the
Acorn-BBC series machines can consider not owning a copy of this
reference manual.

ISBN 0 947929 05 3                                             £19.95
