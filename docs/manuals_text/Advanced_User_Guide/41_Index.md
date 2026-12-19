# Index

*SPOOL                                         20
Index                                            file closing
                                                 file handle
                                                                                           141
                                                                                           204
!BOOT                                  218       OSFSC                                     344
*.                                      12       paged ROM service call                    324
*/                                      12   *T.                                            20
    OSFSC                              343   *TAPE                                20, 164, 192
*B.                                     12   *TAPE12                                        20
*BASIC                                  12   *TAPE3                                         20
*CAT                                    12   *TV                                       20, 168
    OSFSC                              344       OS variable locations                     272
    ROM filing system                  349   *|                                             12
*CO.                                    13   16032 second processor                        435
*CODE                                   13   1MHz bus                   see One megahertz bus
    user vector                        256   6502
*E.                                     14       break flag                                 42
*ENABLE                                 14       bug                                        37
    OSFSC                              345       carry flag                                 41
*EXEC                                   14       decimal mode flag                          42
    file closing                       141       instruction                                43
    file handle                        203       instruction set                            41
    files closed at ESCAPE             149       interrupt disable                          41
    OSFSC                              344       mnemonics                                  43
    paged ROM service call             324       negative flag                              42
*F.                                     15       overflow flag                              42
*FX                                     15       program counter                            42
    summary table                      111       second processor                          434
*FX calls                              109       stack pointer                              42
*H.                                     15       status register                            41
*HELP                                   15       unused flag                                42
    paged ROM service call             323       zero flag                                  41
*KEY                                    15   6522
*L.                                     18       versatile interface adapter               395
*LI.                                    16   6845
*LINE                                   16       address register                          360
    user vector                        256       characters per line                       361
*LOAD                                   18       cursor blanking                           366
*M.                                     18       cursor positions                          367
*MOTOR                        18, 161, 393       cursor shape                              366
*O.                                     18       display blanking                          365
*OPT                               18, 163       fast animation                            373
    OSFSC                              343       horizontal sync                           362
    ROM filing system                  349       horizontal timing                         361
*R.                                     19       interlace control                         364
*REMOTE                                206       introduction                              359
*RO.                                    19       lightpen software                         369
*ROM                              165, 192       lightpens                                 367
    filing system                       19       number of character rows                  363
    paged ROM service calls            324       programming                               360
    paged ROM software                 330       register summary                          375
    ROM filing system                  349       scan lines per character                  366
*RUN                                    19       screen display start address              370
    address                             13       scrolling                                 371
    OSFSC                              344       scrolling example                         374
*S.                                     19       vertical sync                        362, 363
*SAVE                                   19       vertical timing                           362
*SP.                                    20       wrap around                               373

                                         499
6850                                            EQUB, EQUW, EQUD, EQUS               26
   IRQ bit mask                       229       errors                               24
6850 ACIA                                       forward referencing                  25
   read/modify control register       175       from BASIC                           21
76489                                           label                            23, 25
   sound chip                         419       listing                              24
                                                location counter                     25
A                                               macros                               29
Absolute addressing                    36       mnemonics                            43
Absolute, X or Y addressing            37       operand                              23
Accumulator                            41       OPT (options)                        24
Accumulator addressing                 35       syntax                               23
Active low                            493       two pass                             25
Actual colours                        382    Asynchronous                          493
ADC                                   493    Auto-repeat
   conversion complete event          290       countdown timer in zero page       270
   page two locations                 273       countdown timer queue              273
ADC (Add with Carry)                   44    Auto-repeat delay
ADC channel                                     keyboard                           127
   read current channel               196    Auto-repeat rate                      128
   read maximum channel number        197    Available RAM                         245
ADC channel read                      151
ADC conversion forcing                133    B
ADC conversion type                   198    Backslash
ADC end of conversion                 418        in assembler programs              23
ADC number of channel select          132    BASIC
Address bus                           493        level 1                             21
Addressable latch                     419        level 2                         21, 26
Addressing                                       new                                 21
   absolute                            36        ROM socket with BASIC              195
   absolute, X or Y                    37    Baud rate                              493
   accumulator                         35    Baud rate selection for RS423     123, 124
   immediate                           36    BCC (Branch on Carry Clear)             47
   implicit                            35    BCD                                     33
   indexed                             37    BCS (Branch on Carry Set)               48
   indirect                            37    BELL
   modes                               35        channel                           214
   post-indexed indirect               39        duration                          217
   pre-indexed indirect                38        frequency                         216
   relative                            40        sound                             215
   zero page                           36    BEQ (Branch on result zero)            49
   zero page, X or Y                   38    BGETV
ADVAL                                 151        OSBGET                            338
American MOS                                 Bibliography                          491
   differences from UK                 478   Bidirectional                         493
Analogue to digital converter     429, 493   Binary                                 31
   joystick connection                 432   Binary Coded Decimal                   33
AND (Logical AND)                       45   Bit                                   493
Animation                                    BIT (Test memory bits)                 50
   fast hardware                      373    BMI (Branch if negative)               51
ARGSV                                        BNE (Branch if not zero)               52
   OSARGS                             337    BPL (Branch on positive result)        53
ASL (Arithmetic Shift Left)            46    BPUT
Assemb1er                                        fast for Tube                     176
   addressing modes                    35    BPUTV
   conditional assembly                29        OSBPUT                            339
   delimiters                          22
   EQU                                 26

                                         500
BREAK                                  166    Cassette critical flag
   effect control                      205       zero page location                           270
   intercept code                      241    Cassette filing system                     see CFS
   status of last BREAK                244    Cassette LED                                    393
Break flag                              42    Cassette motor
Break vector                           257       control of                                   161
BRK                                           Cassette Port
   handling errors                      28       example input program                        314
   paged ROM service call              322       example output program                       312
   pointer in zero page                272       reading from user software                   313
BRK (errors)                                     software control                             311
   reading active ROM after            194    Cassette relay                              18, 393
BRK (Forced interrupt)                  54    Cassette tape format                            347
BRK vector                             257    Cassette RS423 selection flag             210, 393
BRKV                                   257    Catalogue
Buffer                                 493       *CAT                                          13
   count/purge vector                  264    CFS                                             346
   examine status                      171       page three work space                        278
   flush class of buffer               131       page two work space                          274
   flush specific buffer               138       software select switch                       192
   input code interpretation           224       tape format                                  347
   insert character                    172       timeout counter                              185
   insert vector                       263    CFS options byte
   insertion into                      162       zero page location                           269
   read status                         151    CFS status byte                                 269
   remove vector                       263    Character definition OSWORD                     251
   removing characters from            169    Chip                                            494
   RS423 buffer limit                  208    CLC (Clear carry flag)                           57
Buffer                                        CLD (Clear decimal flag)                         58
   page eight addresses                280    CLI (Clear interrupt disable flag)               59
Buffer busy flags                             Clock                            see system clock
   page two locations                  274    Clock (electronic)                              494
Buffer indices                         274    Clocks in software                              237
Buffers                                       Closing files
   events                              289       OSFIND                                       342
   flushing at ESCAPE                  149    CLV (Clear the overflow flag)                    60
Bug                                           CMP (Compare memory with A)                      61
   in the 6502                          37    CNPV                                            264
   in the cassette system              393    Colour code
Bus                                    355       selection in ULA                             378
   1MHz                                437    Colour palette
Bus signals                                      read OSWORD                                  251
   clock                               355       selection in ULA                             379
   interrupt                           355       write OSWORD                                 252
   read/write                          355    Colours
   reset                               355       actual                                       382
BVC (Branch if overflow clear)          55       flashing                               125, 126
BVS (Branch if overflow set)            56       logical                                      380
Byte                                   494    Command-line interpreter (CLI)                  107
                                              Command-line interpreter                         11
C                                             Control codes
CALL                                             insertion into text                           16
   from BASIC                            28   Countdown timer                 see interval timer
Carry flag                       32, 41, 89   CPU (Central processing unit)                   494
Cassette                                      CPX (Compare memory with X)                      63
   buffer storage                      280    CPY (Compare memory with Y)                      64
   bug                                 393    CRC                                             348
   interblock gaps                      18    CRTC video controller                     see 6845

                                          501
CTRL G                                            Error handling
   channel                                 214       after a BRK                            28
   duration                                217       BRK vectoring                         257
   frequency                               216       using BRK                              54
   sound                                   215    ESCAPE
Cursor                                               effect control                        205
   editing status                          233       event                                 172
   position                                367    Escape                                   292
   position of text cursor                 158       flag                                  147
   positions storage in page 3             275    ESCAPE
   reading graphics cursors                252       providing escape action               227
   shape                                   366       read/write flags                      228
Cursor control                                       returning an ASCII value              227
   in video ULA                            379    Escape character
Cursor editing                             120       insertion into text                    16
Cursor keys                                       ESCAPE character read/write              223
   defining as soft keys                   120    ESCAPE condition acknowledge             149
Cycle (Clock)                              494    ESCAPE condition clear                   147
Cycle numbers                              334    ESCAPE condition set                     148
Cyclic redundancy checking                 348    ESCAPE flag
                                                     zero page location                    272
D                                                 Event
Data bus                                   494       ESCAPE                                172
Data carrier detect                        313       keyboard                              172
DCD                     see data carrier detect   Event disable
DEC (Decrement memory by one)                65      ADC conversion complete               129
Decimal flag                             33, 90      character entering buffer             129
Decimal mode flag                            42      ESCAPE pressed                        129
Default                                              input buffer full                     129
   messages                                  13      interval counter crossing 0           129
Default vector table                       265       network error                         129
DEX (Decrement X by one)                     66      output buffer empty                   129
DEY (Decrement Y by one)                     67      RS423 error                           129
Directories                                333       start of vertical sync                129
Disc drive timings                         246       user                                  129
Disc filing system                         350    Event enable
Disc upgrades                              480       ADC conversion complete                130
                                                     character entering buffer              130
                                                     ESCAPE pressed                         130
E                                                    input buffer full                      130
Econet                                               interval counter crossing 0            130
   event                                   293       network error                          130
   hardware                                427       output buffer empty                    130
   OS call interception status             211       RS423 error                            130
   read character status                   211       start of vertical sync                 130
   write character status                  211       user                                   130
   zero page work space                    267    Event vector                         258, 288
Econet filing system                       351    Events                                    287
Econet vector                              260       ADC conversion complete                290
Editing status of cursor                   233       character entering input buffer        290
Editing using the cursor                   120       disabling                              129
Electrical specification for 6522          398       Econet error                           293
End-of-conversion for ADC                  418       enabling                               130
End-of-file check                          150       ESCAPE condition detected              292
Envelope command OSWORD                    250       generator of using OSEVEN              107
EOR (exclusive OR memory with A)            68       handling routines                      288
EQU                                                  input buffer full                      289
   in assembler programs                    26       interval timer crossing zero           291

                                              502
   output buffer empty                289      RS423 input suppression              209
   page two flags                     273      RS423 use                            199
   RS423 error                        292      RS423/cassette selection             210
   user                               293      soft key consistency                 238
   vertical sync                      291      user                            117, 235
EVNTV                            258, 288   Flags
Example                                        determining ESCAPE effects          228
   hardware scrolling                374    Flashing
   MODE 8 implementation             383       control in ULA                      378
Exploding soft character RAM         136    Flashing colours                       173
Extended                                       duration of 1st colour              125
   messages                        13, 18      duration of 2nd colour              126
Extended vector space                281       read/write flash counter            201
Extended vectors                     326       read/write mark period              201
                                               read/write space period             201
F                                           Floppy disc
Field                                494       hardware                            427
File attributes                                upgrade                             480
    OSFILE                           336    Flushing buffers                       131
File handle for *EXEC file           203    Font
File handle for * SPOOL file         204       reading character definitions       251
File options                         163       storage                             281
Files                                333    Font
Files opening/closing                          flags on page 2                     278
    OSFIND                           342    Font explosion
FILEV                                          paged ROM service call              325
    OSFILE                           335       read definition state               191
Filing system                               FRED
    messages                          18       expansion bus                       437
Filing systems                       333       reading and writing                 170
    control vector                   343    Function keys
    cycle numbers                    334       plus CTRL                           225
    directories                      333       plus SHIFT                          225
    files                            333       plus SHIFT+CTRL                     225
    initialise paged ROM call        325       soft key status                     225
    paged ROM implementation         328
    Tube                             345    G
    zero page work space             268    Get Byte
FINDV                                          OSBGET                              338
    OSFIND                           342    Graphics
Fire buttons on joysticks            418       OS ROM table                        282
Flag                                        Graphics byte mask
    6502 break                         42      zero page location                  268
    6502 carry                         41   Graphics colour bytes
    6502 interrupt disable             41      zero page locations                 268
    6502 negative                      42   Graphic colour cell                    269
    6502 overflow                      42   Graphics cursor OSWORD                 252
    6502 unused                        42   Graphic origin
    6502 zero                          41      storage in page 3                   275
    carry                          32, 89   GSINIT                                 105
    decimal                        33, 90   GSREAD                                 106
    escape                           147
    indicating speech presence       231    H
    indicating Tube presence         230    Handshaking                            494
    interrupt disable              59, 91   Hard BRK                               244
    overflow                       32, 60   Hardware
    printer destination              239      introduction                         353
    read RS423 control flag          200      screen wrap around                   419

                                        503
High order address                        154    J
HIMEM                                     156    JIM
Host processor                            433       expansion bus                 438
                                                    reading and writing           170
I                                                JMP (Jump to new location)        72
I/O processor memory                             Joysticks
    read OSWORD                           249       connections                   432
    write OSWORD                          249       fire buttons                  418
Immediate addressing                       36    JSR (Jump subroutine)             73
Implicit addressing                        35
INC (Increment memory by one)              69    K
Index registers                            41    Key
indexed addressing                         37       read with time limit          153
Indirect addressing                        37    Key number table                 142
INKEY                                     153    Key numbers
INKEY countdown timer                               summary                       456
    page two location                     273    Keyboard
Input buffer (OSWORD 0)                             auto-repeat delay             127
    zero page location                    270       auto-repeat rate              128
Input line OSWORD                         248       buffer status                 151
input stream selection                    118       control vector                262
Instruction                                         disable                       206
    6502                                    43      empty keyboard buffer         138
    cycle                                   43      event                         172
Instruction set for the 6502                41      function keys f0–f9           225
INSV                                      263       input buffer storage          279
Interlace                             168, 20       input select                  186
Internal key numbers table                142       insert character in buffer    172
Interrupt                                 495       interrupts                    187
    bit masks                             229       LEDs                          139
    disable flag                    41, 59, 91      links                         246
    forced                                  54      locking                       206
    return from                             86      read status                   207
    unrecognised (paged ROM)              322       scan from 16                  145
Interrupt vectors                         258       scanning                      144
Interrupts                                297       selection for input            18
    example program                  306, 307       semaphore                     187
    interception                          305       translation table             183
    keyboard                              187       write status                  207
    maskable                              296    Keyboard auto repeat count
    non-maskable                          296       page two location             273
    OS processing                         299    Keyboard auto repeat timer
    serial processing                     300       zero page location            270
    system VIA                            302    Keyboard auto-repeat delay
    user VIA                              304       read/write                    202
    vectors                               298    Keyboard auto-repeat rate        202
    VIAs                                  413    Keyboard scan ignore character
    zero page accumulator storage         272       zero page location            271
Interval timer                                   Keys
    crossing zero event                   291       function keys f0–f9           225
    page two address                      272    Keys pressed information         142
    read OSWORD                           249    KEYV                             262
    write OSWORD                          249
INX (Increment X by one)                   70
INY (Increment Y by one)                   71
IRQ1V                                258, 298
IRQ2V                                258, 299

                                             504
L                                     N
Label                                 Negative flag                       42
   in assembler programs        25    Negative numbers
Language                                 in machine code                  31
   zero page work space        267    Net
Language ROM                             printer                     121, 260
   entering                    166       station identity register        428
Language ROM number            243    NETV                                260
Language workspace             279    NMI                                 296
Languages                                handling routine address         281
   in paged ROMs               327       paged ROM service calls          323
   paged ROM entry point       325       zero page work space             267
   workspace available         328    Noise generator                     421
Latch                          495    Non maskable interrupts             296
LDA (Load A from memory)        74    NOP (No operation)                   78
LDX (Load X from memory)        75
LDY (load Y from memory)        76    O
LED                            495    On error
   cassette motor              161       abort                            18
LEDs                                     prompt for re-entry              18
   on the keyboard             140    One megahertz bus
Lightpens                                cleaning up                     444
   construction                368       FRED—for peripherals            437
   software                    369       hardware requirements           447
   strobe unit                 418       introduction                    437
Line input OSWORD              248       JIM—memory expansion            438
Link options                   482       signal definitions              440
Load file                                timing                          447
   OSFILE                      335    Opcode                             495
Location counter                      Open collector                     495
   in assembler programs        25    Open files
Logical colours                380       OSBGET                          338
LPSTB signal                   418       OSBPUT                          339
LSR (Logical Shift Right)       77       OSFILE                          337
                                         OSGBPB                          339
M                                     Opening files
Machine code                   495       OSFIND                          342
  arithmetic                    31    Operand                            495
Macros                                Operating system
  in assembler programs         29       OSBYTES                         109
Maskable interrupts            296       version number                  116
Masks for interrupts           229    Operating system                   101
Memory mapped I/O                        GSINIT                          105
  reading and writing from     170       GSREAD                          106
Memory refresh                 359       input                           101
Memory usage                   267       non-vectored OSRDCH             103
Messages                                 non-vectored OSWRCH             102
  default                        13      OSASCI                          104
  extended                   13, 18      OSCLI                           107
  filing system                  18      OSEVEN                          107
Mnemonic                       495       OSNEWL                          103
Mnemonics                        43      OSRDCH                          102
MODE 8                                   OSRDRM                          106
  implementation               383       OSWRCH                          101
                                         output                          101
                                         VDU character output            104

                                  505
Operating system high-water mark       136, 155     read line                                 248
OPT                                          24     read palette                              251
Options                                             read pixel value                          250
   on files                                 163     read system clock                         248
Options at start up                         246     sound command                             250
ORA (OR A with memory)                       79     summary                                   247
OS command                                          unrecognised                              256
   paged ROM activation                     321     user                                      256
   unrecognised command                     321     write I/O processor memory                249
OS command, unrecognised                            write interval timer                      249
   OSFSC                                    344     write palette                             252
OS commands                                         write system clock                        249
   paged ROMs                                11     zero page register storage                271
   zero page text pointer                   271   OSWRCH                                101, 104
   zero page work space                     268   Output stream selection                     119
OS ROM tables                               282   Output stream status                        232
OS variables                                      Overflow flag                   32, 42, 60, 232
   read start address of                    180
OS version number                            15   P
OSARGS                                      337   Page                                       496
   CFS                                      346   Page mode                                  220
OSASCI                                      104   Paged ROM select register
OSBGET                                      338      zero page RAM copy                      271
   CFS                                      346   Paged ROMs
OSBPUT                                      339      *HELP service call                      323
   CFS                                      346      *ROM software                           330
   ROM filing system                        349      absolute workspace claim                320
OSBYTE                                               address pointer                         271
   paged ROM service call                   322      auto boot                               321
   summary table                            111      BRK service call                        322
   zero page register storage               271      claim static work space                 323
OSBYTES                                     109      copyright string                        319
OSCLI                                       107      EXEC/SPOOL closure warning              324
OSEVEN                                      107      expanded vectors location               281
OSFILE                                      335      filing systems                          328
   CFS                                      346      font explosion warning                  325
   filing system                            349      information table                       273
OSFIND                                               initialise filing system                325
   CFS                                      346      language entry point                    325
   ROM filing system                        349      language ROMs                           327
OSFSC                                       343      NMI service calls                       323
   CFS                                      346      OS command                              321
OSGBPB                                      339      OS commands                              11
   CFS                                      346      private work space addresses            281
OSHWM                             136, 154, 188      private work space claim                321
   read                                     189      read byte                               106
   write                                    189      read ROM info table address             182
OSNEWL                                      103      read ROM pointer table address          181
OSRDCH                                      102      recognition bytes                       317
OSRDRM                                      106      ROM filing system                       324
OSWORD                                      247      ROM type byte                           317
   envelope command                         250      select register                         393
   paged ROM service call                   322      service call entry                      320
   parameter block                          247      service call types                      320
   read character definition                251      service request                         167
   read graphics cursor positions           252      sockets                                 395
   read I/O processor memory                249      title string                            319
   read interval timer                      249      Tube service calls                      325

                                              506
   unrecognised interrupt          322   R
   unrecognised OSBYTE             322   RAM                                    496
   unrecognised OSWORD             322   RAM available                          245
   vectored entry                  326   Raster scan display                    359
   vectors claimed service call    324   Read byte from an open file
   version number                  319      OSBGET                              338
   version string                  319      OSGBPB                              339
Palette                                  Read byte in paged ROM                 106
   read OSWORD                     251   Read character (OSRDCH)                102
   write OSWORD                    252   Read character from string             106
Palette selection                        Read file attributes
   in video ULA                    379      OSARGS                              337
Parallel                           496      OSFILE                              335
Parallel printer                   121   Read I/O processor memory              249
Parameter block                     28   Read line OSWORD                       248
Parasite processor                 434   Read user flag                         117
Pass                                     Refresh                                496
   in assembling programs           25   Register                               496
Peripheral                         496   Relative addressing                      40
PHA (Push A onto stack)             80   Relay for cassette motor               393
PHP (Push status onto stack)        81   REMV                                   263
Phrase ROM                               REPORT                               21, 28
   logical number storage          271   Reset
Physical colours                   382      soft keys                            134
Pixel value OSWORD                 250   ROL (Rotate Left)                        84
PLA (Pull A from stack)             82   Rollover                                497
PLOT numbers                             Rollover on keyboard input              142
   expansions                      261   ROM                                     497
   summary                         460      current language ROM number          243
PLP (Pull Status from stack)        83      number containing BASIC              195
POINT                                    ROM active at last BRK                  194
   read pixel value                250   ROM filing system                  165, 349
Poll                               496      address pointer                      271
POS                                158      data format                          349
Post-indexed indirect addressing    39      logical ROM number storage           271
Power up                           356      paged ROM service calls              324
Pre-indexed indirect addressing     38      software select switch               192
Printer                                  ROM information table                   182
   buffer status                   151   ROM pointer table                       181
   destination flag                239   ROR (Rotate Right)                       85
   empty printer buffer            138   Row multiplication table
   ignore character                122      zero page locations                 269
   ignored character               240   RS423
   networked                       260      buffer storage                      280
   output enabled by VDU 2         139      controlling the cassette Port       311
   port                            425      DCD                                 313
   select output destination       121      empty input buffer                  138
   sections for output             119      empty output buffer                 138
   user defined                    258      error detected event                292
Printer driver                              example program                     311
   going dormant warning           146      handshaking extent                  208
Printers                                    input buffer status                 151
   RS423                           309      input select                        186
Program counter                     42      input suppression flag              209
Put Byte                                    insert character in buffer          172
   OSBPUT                          339      interrupt processing                301
                                            output buffer status                151
                                            printer output                      121

                                     507
   printers                                  309    SHEILA
   read control flag                         200       address &20                         428
   read/write mode                           190       address &30                         395
   read/write use flag                       199       addresses &00–&07                   356
   receive baud rate                         123       addresses &08–&1F                   385
   RTS                                       312       addresses &20–&21                   377
   selection for input                       118       addresses &40–&7F                   397
   selection for output                      119       addresses &80–&BF                   427
   terminals                                 310       addresses &C0–&C2                   429
   transmit baud rate                        124       addresses &E0–&FF                   433
RS423 timeout counter                                  introduction                        356
   zero page location                         270      reading and writing                 170
RS423/cassette selection flag            210, 393   SHIFT+BREAK action                     246
RTI (Return from interrupt)                    86   Slow data bus                          417
RTS                                           312   Sockets for paged ROMs                 395
RTS (Return from subroutine)                   87   Soft BREAK                        166, 244
                                                    Soft character
S                                                      RAM allocation                     136
Save file                                           Soft character explosion state        191
   OSFILE                                     335   Soft character RAM explosion          188
SBC (Subtract memory from A)                   88   Soft key
Screen                                                 *KEY                                15
   selection for output                       119      buffer storage                     281
   vertical position                           20      string length                      219
   wrap around                                373   Soft keys
Screen display            see 6845 and video ULA       11–15                              120
Screen format                                 360      consistency flag                   238
Screen mode                                            function key status                225
   storage in page 3                          276      page two expansion pointer         273
Screen mode at power up                       246      plus CTRL                          225
Screen modes                                  359      plus SHIFT                         225
   layouts                                    462      plus SHIFT+CTRL                    225
Screen positioning                            168      resetting                          134
Scrolling                                              using TAB key                      222
   disabling                                  139   Sound
   example                                    374      buffer storage                     280
   hardware                                   371      channel status                     151
   paged scroll selected                      139      chip                               419
   soft scrolling selected                    139      empty a sound channel buffer       138
SEC (Set Carry flag)                           89      input on 1MHz bus                  442
Second processor                                       suppression status                 213
   16032                                      435   Sound command OSWORD                  250
   6502                                       434   Sound semaphore
   Z80                                        435      page two location                  274
SED (Set Decimal mode)                         90   Spare vectors                         264
SEI (Set interrupt disable flag)               91   Speech
Select input stream                           118      buffer status                       151
Select output stream                          119      buffer storage                      280
Serial                                        497      empty speech buffer                 138
Serial ROM                                             presence flag                       231
   reading of                                 177      processor                      418, 423
Serial ULA                                             read from speech processor          177
   read register                              236      suppression status                  212
Service call entry                                     write to speech processor           178
   paged ROMs                                 320   Spooling
Service call types                            320      selection of                       119

                                                508
STA (Store A in memory)                     92    Two key roll-over
Stack                                      497      zero page locations           270
    position in memory                     272    Two's complement                 31
Stack pointer                                4    TXA (Transfer X to A)            98
Start up message                           218    TXS (Transfer X to S)            99
Start up options                           246    TYA (Transfer Y to A)           100
String processing                          105
STX (Store X in memory)                     93    U
STY (Store Y in memory)                     94    ULA                             497
Subroutine                                           video                        377
    jump to                                 73    Uncommitted logic array         497
    return from                             87    Upgrading to discs              480
Syntax                                            UPTV                            258
    in assembler programs                   35    US MOS
System 6522                     see system VIA       difference from UK           478
System clock                                      User
    page two address                       272       vector                     13, 16
    read OSWORD                            248       zero page                      30
    write OSWORD                           249    User 6522
System VIA                                           IRQ bit mask                 229
    hardware                               417    User defined characters         136
    interrupt processing                   302    User defined keys
    IRQ bit mask                           229       *KEY                           15
                                                  User event                       293
                                                  User flag                   117, 235
T                                                 User port                        425
TAB key definition                          222   User print routine               121
Tape filing system                                User print routines              258
    selection of                            164   User print vector                258
Tape format                                       User vector                      256
    CFS                                     347      indirect via USERV            160
TAX (Transfer A to X)                        95   User VIA
TAY (Transfer A to Y)                        96      interrupt processing          304
Terminals                                         USERV                       160, 256
    RS423                                   310      *CODE                          13
Text colour bytes                                    *LINE                          16
    zero page locations                     268      use through OSWORDs      247, 256
Text cursor                                       USR
    read character from                     159      from BASIC                    28
Text cursor position                        158
Timer                        see interval timer   V
Timer switch                                237   VDU
Tone generators                             420     page three work space         274
Transducer                                  497     read VDU variable value       179
Tri state                                   497     unrecognised codes            261
TSX (Transfer S to X)                        97   VDU character output
Tube                                                entry point                   104
    16032 second processor                  435   VDU codes
    6502 second processor                   434     summary                       459
    fast BPUT                               176   VDU driver
    filing systems                          345     zero page work space          268
    introduction                            433   VDU extension vector            261
    paged ROM service calls                 325   VDU queue                       221
    presence flag                           230     storage in page 3             276
    Read I/O processor memory               249   VDU status                      139
    ULA                                     433     zero page location            268
    Write I/O processor memory              249   VDU variables
    Z80 second processor                    435     read origin of table          184

                                              509
VDUV                                           261   W
Vector                                         253   Wait until vertical sync       135
   break (BRK)                                 257   Windows
   buffer count/purge                          264     storage in page 3            275
   buffer insert                               263   Wrap around for screen         419
   buffer remove                               263   Write a new line (OSNEWL)      103
   default table                               265   Write byte to an open file
   extended                                    326     OSBPUT                       339
   extended vector storage                     281     OSGBPB                       339
   keyboard control                            262   Write character (OSWRCH)       101
   network                                     260   Write file attributes
   spare                                       264     OSARGS                       337
   user                                13, 16, 254     OSFILE                       335
   user printer                                258   Write I/O processor memory     249
   user supplied routines                      254   Write user flag                117
   VDU extension                               261
Vectors                                              Z
   filing system control                       343   Z80 second processor           435
   OSFSC                                       343   Zero flag                       41
   paged ROM service call                      324   Zero flag
Versatile interface adapter              see VIA        OS usage                    267
Version                                                 user                         30
   operating system                             15   Zero page addressing            36
Version number                                 116   Zero page, X or Y addressing    38
Vertical sync
   event                                       291
   wait                                        135
VIA
   counter                                     404
   data direction registers                    400
   handshaking                                 403
   interrupts                                  408
   printer                                     425
   pulse counting                              408
   register summary                            399
   shift register                              408
   system                                      417
   user                                        425
Video RAM start address
   for any screen mode                         157
   for currently selected mode                 156
Video subsystem          see 6845 and Video ULA
Video ULA                                      377
   characters per line control                 378
   colour mode selection                       378
   cursor control                              379
   flash control                               378
   palette register                            379
   read registers                              193
   teletext selection                          378
   write control register                      173
   write palette register                      174
Volume control                                 420
VPOS                                           158

                                                 510
THE ADVANCED USER GUIDE
FOR THE BBC MICROCOMPUTER
This book is an essential supplement to the ‘User Guide’ provided with the
BBC microcomputer. A vast amount of useful information has been laid out
within these pages to provide the user of the BBC micro with an invaluable
reference guide, and thorough indexing and cross referencing makes all this
new data highly accessible.
The three authors are members of Cambridge University and between them
have extensive experience of using, programming and writing about the
BBC micro in a wide range of applications. Instead of merely complaining
about the lack of a well written, accurate book containing advanced
programming information, the authors decided to write it.
Information contained in ‘The Advanced User Guide’ covers both the
software and the hardware of the BBC microcomputer. Some of the many
areas covered are:
l The BASIC assembler
l A full 6502 machine code reference section
l A complete description of ALL the *FX/OSBYTE calls
l How to implement paged ROM software
l Use of events and interrupts
l A complete description of operating system workspace
l Programming the video circuitry including how to implement a 10K, 16
  colour graphics mode (model A or B)
l Full descriptions of the video and serial ULAs
l Full interfacing details including use of the user port, 1 MHz bus,
  analogue port and the Tube
l A comprehensive description of the BBC micro’s internal hardware
l A full circuit diagram
No serious programmer of the BBC micro can consider not owning a copy
of this invaluable reference material.
