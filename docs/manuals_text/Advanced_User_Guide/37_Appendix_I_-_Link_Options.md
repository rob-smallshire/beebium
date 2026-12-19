# Appendix I - Link Options

S39
                                                                                                                   S23

                                                               S6*

                                                               S5*              S11                               S24
                                                                                                                               S25
                                                                                                                                                    S31
                                                       S3*

                                                     S2

                                                                                                                                     S29

                                                                                                                                     S28

                                                                     S9

                                                                                                   S19

482
                                                     S1
                                                                                             S15
                                                                                                                                                                            Appendix I – Link Options

                                                                                                                                       S27
                                                                                                   S16

      Figure I – Link positions on circuit board
                                                                                       S12
                                                                                                     S21                                                        S33
                                                                                                            S22                  S26
                                                                                             S13                         S34                                    S32
                                                                S7
                                                                                                           S20
                                                                                      S14          S18
                                                                                             S17

                                                                                                                                                      S30A            S38
                                                      S4            S8    S10                                                          S35    S36
                                                                                                                                                          S37   S30B

                                                   * ISSUE 3 ONLY
There are several options which can be selected using the
links on the main circuit board. These generally take one of
three forms, a printed circuit track, a soldered wire link or a
plug-in jumper. In the list which follows, the link positions
are described in points of the compass. On this basis NORTH
is the direction looking from the keyboard towards the back
of the BBC microcomputer. The default setting is marked
with a *. All of the link positions are illustrated in Figure I.

1.   NORTH *            selects printer strobe on printer
                        connector.
     SOUTH              selects 6522 CA2 connected to printer
                        strobe
     TYPE               circuit board track
     Note               not fitted to issues 1–3

2.   OPEN               enables Econet NMI
     CLOSED *           disables Econet NMI
     TYPE               wire link
     Note               NEVER fit this link with IC91 fitted

3.                      Selects the clock base frequency for
                        Econet. This bank of 9 links is only
                        fitted on issues 1–3

4.   EAST *             5.25 inch disc select
     WEST               8 inch disc select
     TYPE               circuit board track

5.   NORTH              enable Econet clock
     SOUTH              disable Econet clock
     Note               only fitted to issues 1–3

6.   NORTH              divide Econet clock by 2
     SOUTH              divide Econet clock by 4
     Note               only fitted to issues 1–3

7.   WEST               connects pin 30 of 8271 FDC chip to
                        +5 volts.
     EAST *             connects pin 30 of 8271 FDC chip to 0
                        volts.
     TYPE               circuit board track

                              483
8.    OPEN       disconnects disc head load signal from
                 PL8
      CLOSED *   connects disc head load signal to PL8

9.    OPEN       enables disc NMI
      CLOSED *   disables disc NMI
      Note       this link must be OPEN when IC78 is
                 fitted.

10. WEST *       select 5.25 inch disc
    EAST         select 8 inch disc

11.              This block of 8 links selects the Econet
                 ID. The NORTH connection is the least
                 significant bit. A different Econet ID
                 will be assigned to each station on an
                 Econet system. Refer to the Econet
                 manual for more details.

12. CLOSED       connects ROM select line A to 0v
                 (model A)
      OPEN *     ROM select line is driven by IC76
                 (model B)
      Note       do NOT make this link with IC76
                 fitted

13. CLOSED       connects ROM select line B to 0v
                 (model A)
      OPEN *     ROM select line is driven by IC76
                 (model B)
      Note       do NOT make this link with IC76
                 fitted

14. OPEN         disables JIM, enables ROM output
                 from page &FD
      CLOSED *   enables JIM, disables ROM output
                 from page &FD
      Note       if link 14 is OPEN then link 15 must
                 be CLOSED and R72 must be fitted

                       484
15. OPEN            enables fast access to page &FD via
                    IC23
   CLOSED *         disables fast access to page &FD
   Note             link 15 must be CLOSED and R72
                    fitted when link 14 is OPEN.

16. OPEN            enables fast access to page &FC via
                    IC23
   CLOSED *         disables fast access to page &FC
   Note             link 16 must be CLOSED and R73
                    fitted when link 17 is OPEN

17. OPEN            disables FRED, enables ROM output
                    from page &FC
   CLOSED *         enables FRED, disables ROM output
                    from page &FC
   Note             if link 17 is OPEN then link 16 must
                    be CLOSED and R73 must be fitted

18. NORTH *         fast access to IC100 memory chip
    SOUTH           slow access to IC100 memory chip

19. WEST            slow access to memory chips IC52,
                    IC88 and IC101
   EAST *           fast access to memory chips IC52,
                    IC88 and IC101
   Note             diodes D10, D11 and D12 can be
                    removed to speed up ROMs IC101,
                    IC88 and IC52 respectively when link
                    19 is in the WEST position.

20. NORTH *         ROMSEL provides HIGH ROM select
                    bit to IC20
   SOUTH            A13 provides HIGH ROM select bit to
                    IC20

21. NORTH/SOUTH IC51 = blocks &08–&0B
    x2           IC52, IC88, IC100 & IC101 = blocks
                 &0C–&0F
    EAST/WEST x2 IC51 = blocks &0C–&0F
    *            IC52, IC88, IC100 & IC101 = blocks
                 &08–&0B

                          485
22. NORTH *    ROMSEL provides the LOW ROM
               select bit to IC20
       SOUTH   A12 provides the LOW ROM select bit
               to IC20

23. OPEN *     RS423 DATA line not terminated
    CLOSED     RS423 DATA line is terminated
    Note       see Note for link 24

24. OPEN *     RS423 CTS line not terminated
    CLOSED     RS423 CTS line is terminated
    Note       It is not normally necessary to
               terminate the RS423 lines unless high
               baud rates or long interconnecting
               wires are being used.

25. NORTH *    32K RAM select (model B)
    SOUTH      16K RAM select (model A)

26. WEST *     NORMAL video output
    EAST       INVERTED video output

27. WEST *     5.25 inch disc 8MHz clock select
    EAST       8 inch disc 16MHz clock select

28. WEST *     base baud rate select
    EAST       1200 baud rate select
    Note       RS423 rate is affected with link 28 set
               EAST

29. WEST       1200 baud rate select
    EAST *     base baud rate select
    Note       RS423 rate is affected with link 29 set
               WEST

30a.           used to ‘WIRE-OR’ two or more ROM
&              select signals
30b.
       Note    see links 34–38 and the circuit
               diagram.

                     486
31. WEST *     positive CSYNC to RGB video output
    EAST       negative CSYNC to RGB video output

32. WEST *     connects A13 to A13 pin of IC52 and
               IC88
   EAST        connects +5 volts to A13 pin of IC52
               and IC88

33. WEST *     connects A13 to A13 pin of IC100 and
               IC101
   EAST        connects +5 volts to A13 pin of IC100
               and IC101

34. OPEN       allows the OS ROM to be
               ‘WIRE-OR’ed
   CLOSED *    use ordinary OS ROM select from
               IC20
   Note        see full circuit diagram for more
               details

35. OPEN       allows IC52 ROM to be ‘WIRE-OR’ed
    CLOSED *   use ordinary IC52 ROM select from
               IC20
   Note        Link only available on issue 4.
               Replaced by R125 in issues 1–3.

36. OPEN       allows IC88 ROM to be ‘WIRE-OR’ed
    CLOSED *   use ordinary IC88 ROM select from
               IC20
   Note        Link only available on issue 4.
               Replaced by R142 in issues 1–3.

37. OPEN       allows IC100 ROM to be
               ‘WIRE-OR’ed
   CLOSED *    use IC100 ROM select from IC20
   Note        Link only available on issue 4.
               Replaced by R149 in issues 1–3.

                     487
38. OPEN      allows IC101 ROM to be
              ‘WIRE-OR’ed
   CLOSED *   use IC101 ROM select from IC20
   Note       Link only available on issue 4.
              Replaced by R153 in issues 1–3.

39. OPEN *    standard monochrome monitor
              output on BNC socket
   CLOSED     colour output on BNC video socket

                   488
