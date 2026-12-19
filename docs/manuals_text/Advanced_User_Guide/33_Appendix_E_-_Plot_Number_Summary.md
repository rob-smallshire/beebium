# Appendix E - Plot Number Summary

Appendix E – Plot Number Summary
0        Move relative to last point
1        Draw relative to last point in current foreground colour
2        Draw relative to last point in logical inverse colour
3        Draw relative to last point in current background colour
4        Move absolute
5        Draw absolute in current foreground colour
6        Draw absolute in logical inverse colour
7        Draw absolute in current background colour

Higher PLOT numbers have other effects which are related to
the effects given by the values above.
8–15     Last point in line omitted when ‘inverted’ plotting used

16–23    Using a dotted line

24–31    Dotted line, omitting last point

32–63    Reserved for Graphics Extension ROM

64–71    Single point plotting

72–79    Horizontal line filling

80–87    Plot and fill triangle

88–95    Horizontal line blanking (right only)

96–255   Reserved for future expansions

Horizontal line filling

These PLOT numbers start from the specified X,Y
co-ordinates. The graphics cursor is then moved left until the
first non-background pixel is encountered. The graphics
cursor is then moved right until the first non-background
coloured pixel is encountered on the right hand side. If the
PLOT number is 73 or 77 then a line will be drawn between
these two points in the current foreground colour. If the
PLOT number is 72 or 76 then no line is drawn but the cursor
movements are made (these may be read using OSWORD call
with A=&D/13, see chapter 9).

                                            460
Horizontal line blanking right

These PLOT numbers can be used to ‘undraw’ an object on
the screen. They have an the opposite effect to those of the
horizontal line filling functions except that the graphics cursor
is moved right only. PLOT numbers 91 and 95 will cause a
line to be drawn from the specified co-ordinates to the nearest
background coloured pixel to the right in the background
colour. PLOT numbers 89 and 93 move the graphics cursor
but do not cause the line to be blanked.

                              461
