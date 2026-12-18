; entry.s: the smallest program for the entry-SP recording (test_ns32016_entry_sp.py).
;
; Pandora loads it at H'1000 on the coprocessor and gives it control there. The test sets an
; execution breakpoint at that entry and reads SP1 -- the stack pointer the program is entered
; with -- then lets it return to the prompt. The body never runs during the measurement (the
; breakpoint stops the core at the first instruction), so one SVC OS_EXIT is all it needs.
;
; Self-contained, so the test can assemble it with panasm alone: OS_EXIT is Pandora call 17.
; Built by the test with:  panasm asm entry.s --name ENTRY   then oaknut-disc onto a DFS SSD.

OS_EXIT:        .equ    17

        .org    H'1000
        .entry  start
start:  SVC
        .byte   OS_EXIT
