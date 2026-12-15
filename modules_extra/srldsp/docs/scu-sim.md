# SCU DSP simulator (srldspc run)

`tool/scu.cpp`. Written for this module from the SEGA SCU User's Manual (instruction list and flag names) and from what `winder.asm` and `udiv.asm` need. It is not a port of MAME or Mednafen code.

## Model

- Registers: PC, TOP, LOP (12 bit), CT0-3 (6 bit), RA0 and WA0 (word addresses), RX, RY, P and AC (48 bit), ALU latch, flags Z S C. Four 64-word data RAM banks, 256 program words.
- One word per step. Reads see the state before the word; the ALU result of the same word is what `mov alu,a` copies. `mcN` reads and writes increment CTN once; a D1 write to CTN wins over that increment.
- ALU: and or xor add sub (32 bit, on ACL and PL), ad2 (48 bit), sr (arithmetic) rr sl rl rl8. Logic ops clear C. ALU NOP keeps the latch and flags. Flags come from the 32-bit result (48-bit for ad2).
- `mov m,a` and `mov m,p` sign-extend to 48 bits. `mov mul,p` multiplies the RX and RY of the previous word.
- JMP, `mvi ...,pc` and BTM execute the next word (the delay slot) and then jump. `mvi ...,pc` also sets TOP to the delay slot, which is how winder returns from its subroutine with BTM. LPS repeats the next word LOP+1 times.
- DMA completes at once. Hold keeps RA0 or WA0; otherwise it advances by count times the step. Add code 0 is step 0, codes 1 and 2 are one word per word, higher codes are modelled as 2^(code-2) words and reported as a note.

## Checked against

| Check | Result |
| --- | --- |
| `winder.asm` and `winder2.asm` vs C models of their algorithm, 1000 random cases each (32-bit wrap-around, all portal types) | identical memory, including flags and the hit count |
| SEGA `udiv.asm` (recursion through BTM, shifts, subtract) for 7 dividend and divisor pairs | quotients equal C integer division |
| `scale.udsp` (DMA in, MUL, AD2, BTM loop, DMA out) | 16 words times 3 |
| winder's README: winder2 sets edge flags, winder.asm only the checked flag | same behaviour (see below) |

## Not covered

DMA timing and the T0 flag; DMA into program RAM (the simulator stops); the V flag; add codes above 2 (modelled, unvalidated); the exact state of AH after a 32-bit ALU op. No hardware or DSPSIM.EXE comparison has been made.

## Findings in winder.asm

Both came out of writing the C model from the code. Neither is changed here (the files are upstream copies).

1. The depth test in `winder.asm` reads RAM1[13] (the type word) where winder2 reads RAM1[12] (the depth): CT1 is left at 13 after the active-bit test. So winder.asm compares the vertex z with the type word, and with ordinary data nearly every vertex takes the "checked only" path. This matches the README note that winder.asm sets only the checked flag.
2. In both programs, `jmp Z,BACKFACED` is taken when bit 0 of the type word is clear, which runs the "right - left" path. The comments say the opposite (clear means not backfaced, left - right).
