# Appendix D - VDU Code Summary

Appendix D – VDU Code Summary
dec   hex   CTRL   +bytes   function

0     00    @      0        Does nothing
1     01    A      1        Send next character to printer only
2     02    B      0        Enable printer
3     03    C      0        Disable printer
4     04    D      0        Write text at text cursor
5     05    E      0        Write text at graphics cursor
6     06    F      0        Enable VDU drivers
7     07    G      0        Make a short beep (BEL)
8     08    H      0        Move cursor back one character
9     09    I      0        Move cursor forward one character
10    0A    J      0        Move cursor down one line
11    0B    K      0        Move cursor up one line
12    0C    L      0        Clear text area
13    0D    M      0        Carriage return
14    0E    N      0        Paged mode on
15    0F    O      0        Paged mode off
16    10    P      0        Clear graphics area
17    11    Q      1        Define text colour
18    12    R      2        Define graphics colour
19    13    S      5        Define logical colour
20    14    T      0        Restore default logical colours
21    15    U      0        Disable VDU drivers or delete current line
22    16    V      1        Select screen MODE
23    17    W      9        Re-program display character
24    18    X      8        Define graphics window
25    19    Y      5        PLOT K,X,Y
26    1A    Z      0        Restore default windows
27    1B    [      0        ESCAPE value
28    1C    \      4        Define text window
29    ID    ]      4        Define graphics origin
30    1E    ^      0        Home text cursor to top left of window
31    1F    _      2        Move text cursor to X,Y
127   7F    DEL    0        Backspace and delete

                            459
