\ read_mouse.asm
\
\ Turns the AMX ROM's mouse driver on, then reads the mouse with OSWORD 64
\ whenever the C++ test clears &70, into the seven bytes at &72: X and Y (two
\ bytes each), the text X and Y, and the buttons. &70 is &FF when it is done.
\
\ It reads only when asked because OSWORD 64 reads the user port for the
\ buttons, which clears the interrupt flag of a count the ROM has not yet
\ seen: a program that polls it without pause loses most of the counts.
\
\   beebasm -i read_mouse.asm -do mouse.ssd -boot PROG

OSWORD = &FFF1
OSCLI  = &FFF7
SENTINEL = &70
BLOCK    = &72

ORG &2000
.start
    LDA #0
    STA SENTINEL
    LDX #LO(mouse_on)
    LDY #HI(mouse_on)
    JSR OSCLI
.loop
    LDA SENTINEL
    BNE loop
    LDA #64
    LDX #LO(BLOCK)
    LDY #HI(BLOCK)
    JSR OSWORD
    LDA #&FF
    STA SENTINEL
    JMP loop
.mouse_on
    EQUS "MOUSE ON", 13
.end

SAVE "PROG", start, end
