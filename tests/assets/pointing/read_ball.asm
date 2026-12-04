\ read_ball.asm
\
\ Reads a Marconi RB2 tracker ball as its software does: it takes IRQ1V, and at
\ each falling edge of CB1 (X) or CB2 (Y) reads the direction from PB3 or PB4.
\ X at &72 is kept within 0 to 635 and Y at &74 within 0 to 507, in two bytes
\ each, with Y counting upwards.
\
\ Whenever the C++ test clears &70 it reads the buttons, PB0 to PB2, into &78,
\ and sets &70 to &FF. It reads them only when asked because reading port B
\ clears the interrupt flag of a count not yet seen.
\
\   beebasm -i read_ball.asm -do ball.ssd -boot PROG

IRQ1V = &204
ORB   = &FE60
DDRB  = &FE62
IFR   = &FE6D
IER   = &FE6E
SENTINEL = &70
BALL_X   = &72
BALL_Y   = &74
FLAGS    = &76
PINS     = &77
BUTTONS  = &78

MACRO COUNT_UP word, most
    LDA word
    CMP #LO(most)
    BNE up
    LDA word+1
    CMP #HI(most)
    BEQ done
.up
    INC word
    BNE done
    INC word+1
.done
ENDMACRO

MACRO COUNT_DOWN word
    LDA word
    BNE low
    LDA word+1
    BEQ done
    DEC word+1
.low
    DEC word
.done
ENDMACRO

ORG &2000
.start
    SEI
    LDA #0
    STA SENTINEL
    STA DDRB
    LDA #LO(320)
    STA BALL_X
    LDA #HI(320)
    STA BALL_X+1
    LDA #250
    STA BALL_Y
    LDA #0
    STA BALL_Y+1
    LDA IRQ1V
    STA old
    LDA IRQ1V+1
    STA old+1
    LDA #LO(interrupt)
    STA IRQ1V
    LDA #HI(interrupt)
    STA IRQ1V+1
    LDA #&98
    STA IER
    CLI
.loop
    LDA SENTINEL
    BNE loop
    LDA ORB
    AND #7
    STA BUTTONS
    LDA #&FF
    STA SENTINEL
    JMP loop

.interrupt
    LDA IFR
    AND #&18
    BNE ball
    JMP (old)
.ball
    STA FLAGS
    LDA ORB
    STA PINS
    LDA FLAGS
    AND #&10
    BEQ y_axis
    LDA PINS
    AND #&08
    BEQ left
    COUNT_UP BALL_X, 635
    JMP y_axis
.left
    COUNT_DOWN BALL_X
.y_axis
    LDA FLAGS
    AND #&08
    BEQ finished
    LDA PINS
    AND #&10
    BEQ down
    COUNT_UP BALL_Y, 507
    JMP finished
.down
    COUNT_DOWN BALL_Y
.finished
    LDA &FC
    RTI
.old
    EQUW 0
.end

SAVE "PROG", start, end
