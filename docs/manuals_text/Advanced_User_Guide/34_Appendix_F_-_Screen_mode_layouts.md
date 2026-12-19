# Appendix F - Screen mode layouts

Appendix F – Screen mode layouts

MODE 0 Screen layout
Graphics    640 x 256
Colours     2
Text        80 x 32

Registers

R0          Horizontal total                &7F (127)
R1          Characters per line             &50 (80)
R2          Horizontal sync position        &62 (98)
R3          Horizontal sync width           &08 (8)
            Vertical sync time              &02 (2)
R4          Vertical total                  &26 (38)
R5          Vertical total adjust           &00 (0)
R6          Vertical displayed characters   &20 (32)
R7          Vertical sync position          &22 (34)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &07 (7)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &08 (8)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          462
MODE 0

        &3000          &3008                                          &3278
        &3001          &3009                                          &3279
        &3002          &300A                                          &327A
        &3003          &300B                                          &327B
        &3004          &300C                                          &327C
        &3005          &300D                                          &327D
        &3006          &300E                                          &327E
        &3007          &300F                                          &327F
        &3280
        &3281

        &7B06
        &7B07
        &7D80          &7D88                                          &7FF8
        &7D81          &7D89                                          &7FF9
        &7D82          &7D8A                                          &7FFA
        &7D83          &7D8B                                          &7FFB
        &7D84          &7D8C                                          &7FFC
        &7D85          &7D8D                                          &7FFD
        &7D86          &7D8E                                          &7FFE
        &7D87          &7D8F                                          &7FFF

                                                                     8 PIXELS
    7           6       5          4         3         2     1   0
                                                                     1 BIT/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.

                                                 463
MODE 1 Screen layout
Graphics    320 x 256
Colours     4
Text        40 x 32

Registers

R0          Horizontal total                &7F (127)
R1          Characters per line             &50 (80)
R2          Horizontal sync position        &62 (98)
R3          Horizontal sync width           &08 (8)
            Vertical sync time              &02 (2)
R4          Vertical total                  &26 (38)
R5          Vertical total adjust           &00 (0)
R6          Vertical displayed characters   &20 (32)
R7          Vertical sync position          &22 (34)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &07 (7)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &08 (8)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          464
MODE 1

        &3000          &3008                                          &3278
        &3001          &3009                                          &3279
        &3002          &300A                                          &327A
        &3003          &300B                                          &327B
        &3004          &300C                                          &327C
        &3005          &300D                                          &327D
        &3006          &300E                                          &327E
        &3007          &300F                                          &327F
        &3280
        &3281

        &7B06
        &7B07
        &7D80          &7D88                                          &7FF8
        &7D81          &7D89                                          &7FF9
        &7D82          &7D8A                                          &7FFA
        &7D83          &7D8B                                          &7FFB
        &7D84          &7D8C                                          &7FFC
        &7D85          &7D8D                                          &7FFD
        &7D86          &7D8E                                          &7FFE
        &7D87          &7D8F                                          &7FFF

                                                                     4 PIXELS
    7           6       5          4         3         2     1   0
                                                                     2 BITS/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.

                                                 465
MODE 2 Screen layout
Graphics    160 x 256
Colours     16
Text        20 x 32

Registers

R0          Horizontal total                &7F (127)
R1          Characters per line             &50 (80)
R2          Horizontal sync position        &62 (98)
R3          Horizontal sync width           &08 (8)
            Vertical sync time              &02 (2)
R4          Vertical total                  &26 (38)
R5          Vertical total adjust           &00 (0)
R6          Vertical displayed characters   &20 (32)
R7          Vertical sync position          &22 (34)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &07 (7)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &08 (8)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          466
MODE 2

        &3000          &3008                                          &3278
        &3001          &3009                                          &3279
        &3002          &300A                                          &327A
        &3003          &300B                                          &327B
        &3004          &300C                                          &327C
        &3005          &300D                                          &327D
        &3006          &300E                                          &327E
        &3007          &300F                                          &327F
        &3280
        &3281

        &7B06
        &7B07
        &7D80          &7D88                                          &7FF8
        &7D81          &7D89                                          &7FF9
        &7D82          &7D8A                                          &7FFA
        &7D83          &7D8B                                          &7FFB
        &7D84          &7D8C                                          &7FFC
        &7D85          &7D8D                                          &7FFD
        &7D86          &7D8E                                          &7FFE
        &7D87          &7D8F                                          &7FFF

                                                                     2 PIXELS
    7           6       5          4         3         2     1   0
                                                                     4 BITS/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.

                                                 467
MODE 3 Screen layout
Graphics    Not available
Colours     2
Text        80 x 25

Registers

R0          Horizontal total                &7F (127)
R1          Characters per line             &50 (80)
R2          Horizontal sync position        &62 (98)
R3          Horizontal sync width           &08 (8)
            Vertical sync time              &02 (2)
R4          Vertical total                  &1E (30)
R5          Vertical total adjust           &02 (2)
R6          Vertical displayed characters   &19 (25)
R7          Vertical sync position          &1B (27)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &09 (9)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &09 (9)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                            468
MODE 3

        &4000          &4008                                          &4278
        &4001          &4009                                          &4279
        &4002          &400A                                          &427A
        &4003          &400B                                          &427B
        &4004          &400C                                          &427C
        &4005          &400D                                          &427D
        &4006          &400E                                          &427E
        &4007          &400F                                          &427F
        BLANK          BLANK                                          BLANK
        BLANK          BLANK                                          BLANK
        &4280
        &4281

        &7987
        BLANK          BLANK                                          BLANK
        BLANK          BLANK                                          BLANK
        &7C00          &7C08                                          &7E78
        &7C01          &7C09                                          &7E79
        &7C02          &7C0A                                          &7E7A
        &7C03          &7C0B                                          &7E7B
        &7C04          &7C0C                                          &7E7C
        &7C05          &7C0D                                          &7E7D
        &7C06          &700E                                          &7E7E
        &7C07          &700F                                          &7E7F
        BLANK          BLANK                                          BLANK
        BLANK          BLANK                                          BLANK

                                                                     8 PIXELS
    7           6       5          4         3         2     1   0
                                                                     1 BIT/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.

                                                 469
MODE 4 Screen layout
Graphics    320 x 256
Colours     2
Text        40 x 32

Registers

R0          Horizontal total                &3F (63)
R1          Characters per line             &28 (40)
R2          Horizontal sync position        &31 (49)
R3          Horizontal sync width           &04 (4)
            Vertical sync time              &02 (2)
R4          Vertical total                  &26 (38)
R5          Vertical total adjust           &00 (0)
R6          Vertical displayed characters   &20 (32)
R7          Vertical sync position          &22 (34)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &07 (7)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &08 (8)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          470
MODE 4

        &5800         &5808                                               &5938
        &5801         &5809                                               &5939
        &5802         &580A                                               &593A
        &5803         &580B                                               &593B
        &5804         &580C                                               &593C
        &5805         &580D                                               &593D
        &5806         &580E                                               &593E
        &5807         &580F                                               &593F
        &5940
        &5941

        &7D86
        &7D87
        &7EC0         &7EC8                                               &7FF8
        &7EC1         &7EC9                                               &7FF9
        &7EC2         &7ECA                                               &7FFA
        &7EC3         &7ECB                                               &7FFB
        &7EC4         &7ECC                                               &7FFC
        &7EC5         &7ECD                                               &7FFD
        &7EC6         &7ECE                                               &7FFE
        &7EC7         &7ECF                                               &7FFF

                                                                         8 PIXELS
    7           6      5         4         3         2        1      0
                                                                         1 BIT/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.
&4000 should be subtracted from each screen location on a Model A.

                                               471
MODE 5 Screen layout
Graphics    160 x 256
Colours     4
Text        20 x 32

Registers

R0          Horizontal total                &3F (63)
R1          Characters per line             &28 (40)
R2          Horizontal sync position        &31 (49)
R3          Horizontal sync width           &04 (4)
            Vertical sync time              &02 (2)
R4          Vertical total                  &26 (38)
R5          Vertical total adjust           &00 (0)
R6          Vertical displayed characters   &20 (32)
R7          Vertical sync position          &22 (34)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &07 (7)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &08 (8)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          472
MODE 5

        &5800         &5808                                               &5938
        &5801         &5809                                               &5939
        &5802         &580A                                               &593A
        &5803         &580B                                               &593B
        &5804         &580C                                               &593C
        &5805         &580D                                               &593D
        &5806         &580E                                               &593E
        &5807         &580F                                               &593F
        &5940
        &5941

        &7D86
        &7D87
        &7EC0         &7EC8                                               &7FF8
        &7EC1         &7EC9                                               &7FF9
        &7EC2         &7ECA                                               &7FFA
        &7EC3         &7ECB                                               &7FFB
        &7EC4         &7ECC                                               &7FFC
        &7EC5         &7ECD                                               &7FFD
        &7EC6         &7ECE                                               &7FFE
        &7EC7         &7ECF                                               &7FFF

                                                                         4 PIXELS
    7           6      5         4         3         2        1      0
                                                                         2 BITS/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.
&4000 should be subtracted from each screen location on a Model A.

                                               473
MODE 6 Screen layout
Graphics    Not available
Colours     2
Text        40 x 25

Registers

R0          Horizontal total                &3F (63)
R1          Characters per line             &28 (40)
R2          Horizontal sync position        &31 (49)
R3          Horizontal sync width           &04 (4)
            Vertical sync time              &02 (2)
R4          Vertical total                  &1E (30)
R5          Vertical total adjust           &02 (2)
R6          Vertical displayed characters   &19 (25)
R7          Vertical sync position          &1B (27)
R8          Interlace mode bits 0,1         &01 (1)
            Display delay bits 4,5          &00 (0)
            Cursor delay bits 6,7           &00 (0)
R9          Scan lines per character        &09 (9)
R10         Cursor start, blink, type       &67 (103)
            Cursor start (bits 0–4)         &07 (7)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &09 (9)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                            474
MODE 6

        &6000         &6008                                               &6138
        &6001         &6009                                               &6139
        &6002         &600A                                               &613A
        &6003         &600B                                               &613B
        &6004         &600C                                               &613C
        &6005         &600D                                               &613D
        &6006         &600E                                               &613E
        &6007         &600F                                               &613F
        BLANK         BLANK                                               BLANK
        BLANK         BLANK                                               BLANK
        &6140
        &6141

        &7CC7
        BLANK         BLANK                                               BLANK
        BLANK         BLANK                                               BLANK
        &7E00         &7E08                                               &7F38
        &7E01         &7E09                                               &7F39
        &7E02         &7E0A                                               &7F3A
        &7E03         &7E0B                                               &7F3B
        &7E04         &7E0C                                               &7F3C
        &7E05         &7E0D                                               &7F3D
        &7E06         &7E0E                                               &7F3E
        &7E07         &7E0F                                               &7F3F
        BLANK         BLANK                                               BLANK
        BLANK         BLANK                                               BLANK

                                                                         8 PIXELS
    7           6      5         4         3         2        1      0
                                                                         1 BIT/PIXEL

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.
&4000 should be subtracted from each screen location on a Model A.

                                               475
MODE 7 Screen layout
Graphics    TELETEXT graphics only
Colours     TELETEXT
Text        40 x 25

Registers

R0          Horizontal total                &3F (63)
R1          Characters per line             &28 (40)
R2          Horizontal sync position        &33 (51)
R3          Horizontal sync width           &04 (4)
            Vertical sync time              &02 (2)
R4          Vertical total                  &1E (30)
R5          Vertical total adjust           &02 (2)
R6          Vertical displayed characters   &19 (25)
R7          Vertical sync position          &1B (27)
R8          Interlace mode bits 0,1         &03 (3)
            Display delay bits 4,5          &01 (1)
            Cursor delay bits 6,7           &02 (2)
R9          Scan lines per character        &12 (18)
R10         Cursor start, blink, type       &72 (114)
            Cursor start (bits 0–4)         &12 (18)
            Cursor blink (bit 6)            &01 (1)
            Cursor type (bit 5)             &01 (1)
R11         Cursor end                      &13 (19)
R12,R13     Screen start address            Variable
R14,R15     Cursor position                 Variable
R16,R17     Light pen position              Variable

                          476
MODE 7

     &7C00            &7C01                                          &7C27

     &7C28

     &7FC0                                                           &7FE7

N.B. The screen layout is only shown after a clear screen,
it will change when the screen is hard scrolled.
&4000 should be subtracted from each screen location on a Model A.

                                             477
