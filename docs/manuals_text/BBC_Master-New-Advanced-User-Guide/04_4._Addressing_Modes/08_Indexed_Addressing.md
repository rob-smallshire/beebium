# Indexed Addressing

Indexed addressing
The following 5 addressing modes use the X or Y registers as an offset
which is used to modify another address specified in the operand field.
These addressing modes give the program access to a table of memory
locations specified in terms of a base address to which is added the 8 bit
offset value.

4.7 Absolute,X or Y addressing - using an absolute
address+X
These are the simplest indexed addressing modes. An absolute 16 bit
address is specified in the operand field. This should be followed by a
comma and either X or Y. The address used by the instruction will be the
16 bit address + the contents of the register specified.

The X and Y register contents are always taken as positive values in the
range 0 to 255 and so only forward offsets are available (c.f. Relative
addressing, section 4.11).
                 Assembler    Machine code                  Data

             LDA &3000,X       BD 00 30

                                             + =   &3009:    FF

                                  X: 09

                                                       A=    FF

e.g.
           LDA &2800,X       \ load accumulator from &2800+X
           ADC table,Y       \ A=A+?(table+Y)

4.8 Zero page,X addressing - using zero page address+X
This mode is the same as the absolute X addressing mode except that an
8 bit base address is used. The assembler automatically uses this mode,
where available, if a zero page address is specified in the operand field.

                                      22
