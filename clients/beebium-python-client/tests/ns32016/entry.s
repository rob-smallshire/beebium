; entry.s: the smallest program for the entry-SP recording (test_ns32016_entry_sp.py).
;
; Pandora loads it at H'1000 on the coprocessor and gives it control there. It branches to itself
; (BR *+0), so it stays at the entry in user mode and never touches the stack. The test reads SP1
; -- the stack pointer the program is entered with -- two ways:
;
; - the prompt path stops the core at an execution breakpoint on H'1000, before this instruction;
; - the boot path reads the user stack pointer once the machine has settled: the program is still
;   looping on its own user stack, which it has not moved, so SP1 is the one it was entered with.
;
; A program that exited (SVC OS_EXIT) would hand the stack back to Pandora before the boot path
; could read it, so it would show Pandora's stack, not the entry stack; the loop avoids that.
;
; Self-contained, so the test can assemble it with panasm alone. Built by the test with:
;   panasm asm entry.s --name ENTRY   then oaknut-disc onto a DFS SSD.

        .org    H'1000
        .entry  start
start:  BR      start
