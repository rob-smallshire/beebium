# Appendix A - OSBYTE Calls

Appendix A - OSBYTE/*FX Call Summary
dec. hex.   function                                                                            page

0     &00   Print/identify OS version number .....................................427
1     &01   Set user flag ...........................................................................429
2     &02   Select input stream .......................................................105, 241
3     &03   Select output stream .....................................................108, 241
4     &04   Enable/disable cursor editing ............................................225
5     &05   Select printer destination .....................................................422
6     &06   Set printer ignore character .................................................423
7     &07   Set RS423 receive baud rate ................................................242
8     &08   Set RS423 transmit baud rate ..............................................242
9     &09   Set flashing colour mark state duration .............................178
10    &0A   Set flashing colour space state duration ............................179
11    &0B   Set keyboard auto-repeat delay ..........................................224
12    &0C   Set keyboard auto-repeat rate .............................................224
13    &0D   Disable events .......................................................................121
14    &0E   Enable events ........................................................................121
15    &0F   Flush selected buffer class ...................................................143
16    &10   Select ADC channel ..............................................................366
17    &11   Force ADC conversion .........................................................367
18    &12   Reset soft function keys .......................................................227
19    &13   Wait for vertical sync. ..........................................................182
20    &14   Explode character definition RAM .....................................172
21    &15   Flush specific buffer .............................................................143
22    &16   Increment polling semaphore .............................................325
23    &17   Decrement polling semaphore ............................................325
24    &18   Select external sound (Electron) .........................................375
25    &19   Restore default font definitions ..........................................173

OSBYTE/*FX calls &1A (26) to &43 (67) are not used by the OS.

68    &44   Test for sideways RAM .......................................................159
69    &45   Sideways RAM allocation ...................................................160

OSBYTE/*FX calls &46 (70) to &6A (106) are not used by the OS.

107   &6B   Select 1MHz bus/cartridge .................................................413
108   &6C   Select screen memory for direct access ..............................157
109   &6D   Make temporary filing system permanent ........................260

OSBYTE/*FX calls &6E (110) to &6F (111) are not used by the OS.

                                             434
112   &70   Select memory for VDU .......................................................158
113   &71   Select memory for display ...................................................158
114   &72   Write shadow memory use .................................................159
115   &73   Blank or restore palette (Electron) ......................................181
116   &74   Reset sound system (Electron) ............................................375
117   &75   Read VDU status ..................................................................176
118   &76   Make LEDs reflect keyboard status ....................................228
119   &77   Close *SPOOL/*EXEC files .................................................257
120   &78   Write current keys pressed .................................................222
121   &79   Perform keyboard scan ........................................................221
122   &7A   Perform keyboard scan from &10 ......................................222
123   &7B   Printer driver going dormant .............................................425
124   &7C   Clear ESCAPE condition .....................................................147
125   &7D   Set ESCAPE condition .........................................................147
126   &7E   Acknowledge ESCAPE, clear + effects ..............................147
127   &7F   Check for EOF .......................................................................258
128   &80   Read ADC channel ...............................................................365
128   &80   Read buffer status ................................................................143
129   &81   Read key with time limit .....................................................221
129   &81   Read machine type ...............................................................428
130   &82   Read machine high order address ......................................257
131   &83   Read top of OS RAM address (OSHWM) ..........................117
132   &84   Read top of user RAM address (HIMEM) .........................157
133   &85   Read HIMEM address for a given mode ...........................157
134   &86   Read input cursor position (POS and VPOS) ....................175
135   &87   Read character at text cursor and screen mode ................174
136   &88   Perform *CODE ....................................................................425
137   &89   Perform *MOTOR ................................................................262
138   &8A   Insert value into buffer ........................................................144
139   &8B   Perform *OPT .......................................................................258
140   &8C   Perform *TAPE .....................................................................262
141   &8D   Perform *ROM ......................................................................264
142   &8E   Enter language ROM ...........................................................322
143   &8F   Issue paged ROM service request ......................................322
144   &90   Perform *TV ..........................................................................184
145   &91   Get character from buffer ....................................................145
146   &92   Read from FRED, 1 MHz bus ..............................................403
147   &93   Write to FRED, 1 MHz bus ..................................................403
148   &94   Read from JIM, 1 MHz bus .................................................403
149   &95   Write to JIM, 1 MHz bus ......................................................403
150   &96   Read from SHEILA, mapped I/O ......................................403
151   &97   Write to SHEILA, mapped I/O ..........................................403
152   &98   Examine buffer status ..........................................................145
153   &99   Put character into input buffer ...........................................146
154   &9A   Reset flash cycle (Electron) ..................................................180
154   &9A   Write video ULA control register & OS copy ...................180

                                            435
155   &9B   Write video ULA palette register & OS copy ....................181
156   &9C   Read/write 6850 control register and OS copy ................244
157   &9D   Fast Tube BPUT ....................................................................254
158   &9E   Read from speech processor ...............................................374
159   &9F   Write to speech processor ...................................................374
160   &A0   Read VDU variable value ....................................................183
161   &A1   Read CMOS RAM/EEPROM ..............................................356
162   &A2   Write CMOS RAM/EEPROM .............................................358
163   &A3   Reserved for application software
164   &A4   Check for 6502 code .............................................................326
165   &A5   Read output cursor position (POS and VPOS) .................174
166   &A6   Read start address of OS variables (low byte) ..................118
167   &A7   Read start address of OS variables (high byte) .................118
168   &A8   Read address of ROM pointer table (low byte) ................323
169   &A9   Read address of ROM pointer table (high byte) ...............323
170   &AA   Read address of ROM information table (low byte) ........323
171   &AB   Read address of ROM information table (high byte) .......323
172   &AC   Read address of key translation table (low byte) .............223
173   &AD   Read address of key translation table (high byte) ............223
174   &AE   Read start address of VDU variables (low byte) ..............183
175   &AF   Read start address of VDU variables (high byte) .............183
176   &B0   Read/write CFS timeout counter .......................................249
177   &B1   Read/write input source .....................................................105
178   &B2   Read/write keyboard semaphore ......................................230
179   &B3   Read/write primary OSHWM ............................................117
180   &B4   Read/write current OSHWM .............................................117
181   &B5   Read/write RS423 mode .....................................................243
182   &B6   Read character definition explosion state .........................173
182   &B6   Read/write use printer ignore character ...........................423
183   &B7   Read/write cassette/ROM filing system switch ..............263
184   &B8   Read RAM copy of video ULA control register ...............182
185   &B9   Read RAM copy of video ULA palette register ................182
185   &B9   Read/write polling semaphore ..........................................326
186   &BA   Read/write active ROM number at last BRK ...................135
187   &BB   Read/write BASIC ROM number ......................................324
188   &BC   Read current ADC channel .................................................367
189   &BD   Read maximum ADC channel ............................................367
190   &BE   Read/write ADC conversion type .....................................368
191   &BF   Read/write RS423 use flag ..................................................244
192   &C0   Read/write RS423 control flag ...........................................245
193   &C1   Read/write flash counter ....................................................180
194   &C2   Read/write flash mark duration ........................................179
195   &C3   Read/write flash space duration ........................................179
196   &C4   Read/write keyboard auto-repeat delay ...........................224
197   &C5   Read/write keyboard auto-repeat rate ..............................225
198   &C6   Read/write *EXEC file handle ............................................258

                                           436
199   &C7   Read/write *SPOOL file handle .........................................258
200   &C8   Read/write ESCAPE and BREAK effects ..................148, 419
201   &C9   Read/write keyboard disable .............................................228
202   &CA   Read/write keyboard status ...............................................229
203   &CB   Read/write RS423 handshake level ...................................246
203   &CB   Read/write Electron ULA IRQ bit mask ...........................132
204   &CC   Read/write RS423 input suppression flag ........................246
204   &CC   Read/write firm key pointer (Electron) ............................231
205   &CD   Read/write cassette/RS423 selection flag .........................246
205   &CD   Read/write firm key string length (Electron) ...................231
206   &CE   Read/write Econet OS call interception status .................118
207   &CF   Read/write Econet OSRDCH interception status ............118
208   &D0   Read/write Econet OSWRCH interception status ...........118
209   &D1   Read/write speech suppression status ..............................373
210   &D2   Read/write sound suppression status ...............................373
211   &D3   Read/write BELL channel ...................................................374
212   &D4   Read/write BELL amplitude/envelope ............................374
213   &D5   Read/write BELL frequency ...............................................374
214   &D6   Read/write BELL duration .................................................374
215   &D7   Read/write OS startup message and !BOOT options ......419
216   &D8   Read/write soft key string length ......................................227
217   &D9   Read/write lines printed since last page ...........................176
218   &DA   Read/write number of characters in VDU queue ............168
219   &DB   Read/write TAB character ..................................................231
220   &DC   Read/write ESCAPE character ...................................148, 232
221   &DD   Read/write character &C0 to &CF status .........................226
222   &DE   Read/write character &D0 to &DF status .........................226
223   &DF   Read/write character &E0 to &EF status ..........................226
224   &E0   Read/write character &F0 to &FF status ...........................226
225   &E1   Read/write function key status ..........................................226
226   &E2   Read/write SHIFT+function key status ............................226
227   &E3   Read/write CTRL+function key status .............................226
228   &E4   Read/write CTRL+SHIFT+function key status ................226
229   &E5   Read/write ESCAPE key status .........................................149
230   &E6   Read/write ESCAPE effects ................................................149
231   &E7   Read/write user 6522 VIA IRQ bit mask ...........................130
232   &E8   Read/write 6850 IRQ bit mask ...................................131, 247
232   &E8   Read/write external sound semaphore (Electron) ...........375
233   &E9   Read/write system 6522 VIA IRQ bit mask ......................131
234   &EA   Read/write Tube presence flag ..........................................347
235   &EB   Read/write speech processor presence flag ......................373
236   &EC   Read/write output stream destination ..............................109
237   &ED   Read/write cursor editing status .......................................225
238   &EE   Read/write base for numeric keypad ................................230
239   &EF   Read/write shadow state ....................................................159
240   &F0   Read/write country code ....................................................428

                                        437
241   &F1   Read/write user flag ............................................................429
242   &F2   Read/write RAM copy of serial ULA ................................247
243   &F3   Read/write timer switch state ............................................353
244   &F4   Read/write soft key consistency flag .................................227
245   &F5   Read/write printer destination ..........................................422
246   &F6   Read/write printer ignore character ..................................423
247   &F7   Read/write BREAK intercept code (JMP) .........................420
248   &F8   Read/write BREAK intercept code (low byte) .................420
249   &F9   Read/write BREAK intercept code (high byte) ................420
250   &FA   Read/write VDU shadow memory flag ............................158
251   &FB   Read/write display shadow memory flag ........................159
252   &FC   Read/write current language ROM number ....................324
253   &FD   Read/write last BREAK type ..............................................420
254   &FE   Read/write shift key effect .................................................230
254   &FE   Read/write available RAM .................................................160
255   &FF   Read/write start-up options ...............................................421

                                          438
