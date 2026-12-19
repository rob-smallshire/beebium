# 9. Light Pens

0                              0                          0
         1                              1                          1
         2                              2                          2
         3                              3                          3
         4                              4                          4
         5                              5                          5
         6                              6                          6
         7                              7                          7
         8                              8                          8
         9                              9                          9
        10                             10                         10
        11                             11                         11

        Cursor start address = 9       Cursor start address = 9   Cursor start address = 2
        Cursor end address = 9         Cursor end address = 10    Cursor end address = 6

Figure 13.3 - Cursor layout examples

The cursor end register (R11)
This 5 bit write only register sets the cursor end scan line (see diagram).

Mode                      0        1        2       3       4     5       6        7
Cursor end                8        8        8       9       8     8       9       19

Cursor position register (R14 and R15)
This 14 bit read/write register stores the current cursor location. It
consists of 8 low order (R15) and six high order (R14) bits.

13.3.9 Light Pens
A typical light pen consists of a small light sensitive device fixed to the
end of a pen-shaped holder. The sensor picks up the light given out from
the monitor screen and sends an electronic signal into the micro. This
LPSTB (light pen strobe) signal can be decoded (because the screen is
scanned on a raster basis) and the position of the pen head determined.

Light pens can be used for a multitude of tasks such as drawing,
“painting”, designing layouts, playing games etc., but their use in many
applications is limited by the resolution. The reason for this is that a
fairly large area of screen (i.e. perhaps 5mm x 5mm) is ususally required
to provide sufficient light to operate the pen. The maximum resolution
for defining the position of the light pen is therefore a patch on the
screen of this size, so accurate line drawings are impossible. The position
of the light pen is stored to the nearest character position, so this limits
the resolution to a character cell.

                                                 196
