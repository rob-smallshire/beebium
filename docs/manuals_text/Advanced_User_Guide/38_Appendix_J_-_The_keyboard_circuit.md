# Appendix J - The keyboard circuit

Appendix J – The keyboard circuit
The keyboard circuit is connected to the main printed circuit
board by two ribbon cables. The larger of these is fitted to all
BBC microcomputers and carries all key pressed and start-up
option data. The smaller one is connected directly to the
speech processor. With the speech system installed, this extra
connector allows serial ROMs to be plugged in to the hole on
the left hand side of the keyboard.

In the lower right hand corner of the keyboard printed circuit
board, there are two rows of eight holes. These are the
keyboard link options. The operation of these links is defined
by a made or unmade connection. The function of each link
bit is described under OSBYTE &FF. The diagram below
illustrates the layout of the links. If a user wishes to vary the
settings fairly often, it is a good idea to buy a standard 8 way
SPST switch in a 16 pin DIL package, and solder it onto the
keyboard.

                      KEYS                                                             SWITCH ORIENTATION
                                                                                       ON TYPE 2 KEYBOARDS
                                                                                            8
                                                                                            7
                                                                                            6
                                                                                            5
                                                                                            4
                                                                                            3

                      1       2   3   4   5   6   7   8
                                                                                            2
                                                                                            1

                                                                          CORNER OF KEYBOARD

  BIT
                7         6               5               4       3          2          1           0
  NUMBER

  SWITCH
                1         2               3               4       5          6          7           8
  NUMBER

                                                              DEFINES
               NOT    NOT                 DISC DRIVE          ACTION OF          SCREEN MODE
 DESCRIPTION                                                  SHIFT +            AT POWER UP
               USED   USED                SPEED SELECT                           AND AFTER RESET
                                                              BREAK

Figure J – Illustration of the keyboard links

                                                      489
                                                                    PL1
                                                                                                                                                          +5V
                                                                     3
                                                            1MHz
                                                                                                                                                   2     7 10 1
                                                                     11                                                                    6            P T CLR 11
                                                            PA3                                                                                D             QD
                                                                     10                                                                    5            IC1     12
                                                            PA2                                                                                C             QC
                                                                     9                                                                     4                              13
                                                            PA1                                                                                B                  QB
                                                                     8                                                                     3       74LS163                14
                                                            PA0                                                                                A                  QA
                                                                                                                                                        LOAD
                                                                                                                                                           9                                           15 14 13 12
                                                                     4                                                                                                                                A   B  C  D
                                                            KB EN                                                                                                                                                                             IC3
                                                                                                                                                                                                                                             7445
                                                                                                           SW1                                                                                                                                                                                                               +5V
                                                                                                                                                             7                 0              1             2             3             4              5             6             7             8            9
                                                                     2                                                                                   S                      1              2             3             4             5              6             7             9             10           11
                                                            RST
                                                                                                                                                                                                                                                                                                                               R11
                                                                                                                                                                                                                                                                                                                               10KΩ
                                                                                                                        0V                                            12                                                                                                                                                                 11
                                                                     12                                                                        6                 D7
                                                            PA7                                                                                    W                                                                                                                                                                               +5V
                                                                                                                                                                                                                                                                                                        ¦                      R10
                                                                                                                                                                                    ESCAPE           F1            F2            F3            F5             F6            F8            F9            \                      10KΩ
                                                                    PL2                                                      SK1    SK2                               13                                                                                                                                                                 12
                                                                                                                                                                 D6
                                                                     1                                                         1      1                                                                                                                                                                                            +5V

                                                                     10                                                        2      2                                                                                                                                      <             >            ?                      R9
                                                                                                                                                                                      TAB             Z           SPACE           V             B              M             ,             .            /           COPY       10KΩ
                                                                     9                                                                                                14                                                                                                                                                                  1
                                                                                                                 C6                                              D5
                                                                     8                                                                                                                                                                                                                                                             +5V
                                                                                                                 47nF
                                                                                                                                                                                                                                                                                           +            }                      R8
                                                                     7                                                                                  IC2
                                                       ROM                                                                                                                           SHIFT            S             C             G             H              N             L             ;            ]           DELETE     10KΩ
                                                                     6                                                         6      6                                              LOCK
                                                       CARTRIDGE                                                                                                      15                                                                                                                                                                  2
                                                                                                                                                                 D4
                                                       UPGRADE
                                                       ONLY          5                                                         7      7                                                                                                                                                                                            +5V
                                                                                                                                                       74LS251                                                                                                                                          *                      R7                       8
                                                                     4                                                         8      8                                                                                                                                                                                                       IC4
                                                                                                                                                                                     CAPS             A             X             F             Y              J             K             @            :           RETURN     10KΩ
                                                                                                                                                                                     LOCK
                                                                     3                                                         9      9                               1                                                                                                                                                                   3         74LS30
                                                                                                                                                                 D3
                                                                                                                               10     10                                                                                                                                                                                           +5V

490
                                                                     2
                                                                                                                                                                                                                                                                                                        {                      R6
                                                                                                                               11     11
                                                                                                                                                                                       1              2             D             R             6              U             O             P            [                      10KΩ
                                                                                                                               12     12                              2                                                                                                                                                                   4
                                                                                                                                                                 D2
                                                                                                                               13     13                                                                                                                                                                                           +5V

                                                                                                                               14     14                                                                                                                                                                £                      R5
                                                                                                                                                                                      FØ              W             E             T             7              I             9             Ø            —                      10KΩ
                                                                                                                               15     15                              3                                                                                                                                                                   5
                                                                                                                                                                 D1
                                                                                         C6                                                                                                                                                                                                                                        +5V
                                                                    PL1                                                                                                                                                                                                                    =            ~
                                                                                                                                                                                       Q              3             4             5            F4              8            F7                                                           6
                                                                                        47nF                                                                                                                                                                                               –            ^                      R4
                                                                     7                                                                         9                                    D1             D2            D3            D4            D5             D6            D7            D8           D9           D10
                                                            PA6                                                                                    C                                                                                                                                                                           10KΩ
                                                                                                                                                                                    1N4116         1N4116        1N4116        1N4116        1N4116         1N4116        1N4116        1N4116       1N4116       1N4116
                                                                     6                                                                     10                         4
                                                            PA5                                                                                    B             D0
                                                                     5                                                                     11
                                                            PA4                                                                                    A                                   2x
                                                                                                                                                                                                     CTRL
                                                                                                                                                                                      SHIFT
                                                                                                                                                                                                            8             7             6              5             4             3             2            1

                                                                                                                                                                                                                                                    SW2 START UP OPTIONS

      Figure J.2 – Complete Keyboard Circuit Diagram
                                                                     14
                                                            CA2

                                                            +5V      15
                                                                                                             +5V

                                                                          C1     C2     C3          C4

                                                                          47nF   47nF   47nF        22nF

                                                            0V       1
                                                                                                             0V
                                                                                                     +5V

                                                                     16    R1                 LD1
                                                            LED 1
                                                                           470
                                                                     17    R2                 LD2
                                                            LED 2
                                                                           470
                                                                     13    R3                 LD3
                                                            LED 3
                                                                           470
