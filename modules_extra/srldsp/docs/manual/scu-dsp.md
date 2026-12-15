# SCU DSP programmer's manual (srldsp .udsp dialect)

How to write, check, simulate and load programs for the Saturn SCU DSP with `srldspc` and the `.udsp` dialect.

> __Status:__ This repo has a working host toolchain: the `.udsp` front end, the scu-dsp-asm assembler linked into `srldspc`, a checker, a listing and header generator, a disassembler and a simulator. The simulator agrees with C models of winder and winder2 and with the udiv sample. Nothing here has been compared with real hardware or with SEGA's `DSPSIM.EXE`. The Saturn-side loader `<srldsp/srldsp_scu.hpp>` has not run on a Saturn or an emulator. DMA timing, the T0 flag, the V flag, DMA address-add codes above 2 and DMA into program RAM are not modelled or not validated. Statements in this manual marked "unverified" come from the model or from SEGA documents and have no hardware check behind them.

## Contents

1. [Overview and hardware model](#overview-and-hardware-model)
2. [Getting started](#getting-started)
3. [Assembly language reference](#assembly-language-reference)
4. [Instruction reference](#instruction-reference)
5. [Programming guide](#programming-guide)
6. [Saturn integration](#saturn-integration)
7. [Simulator and hardware status](#simulator-and-hardware-status)
8. [Pitfalls and FAQ](#pitfalls-and-faq)
9. [Appendix A: opcode table](#appendix-a-opcode-table)
10. [Appendix B: bit-field table](#appendix-b-bit-field-table)
11. [Appendix C: checker errors and warnings](#appendix-c-checker-errors-and-warnings)

## Overview and hardware model

The SCU DSP is a small fixed-point coprocessor inside the Saturn's System Control Unit. It runs its own program from a private program RAM, works on four private data RAM banks, and reaches work RAM only through its own DMA channel. The SH-2 loads a program, starts it, and waits for it to stop. ![SCU DSP block diagram](diagrams/scu-dsp-blocks.png)

The diagram is schematic and not to scale. Its SVG source is `diagrams/scu-dsp-blocks.svg`.

One 32-bit operation word can drive the ALU, the X bus, the Y bus and the D1 bus at once, so a single word can load two multiplier inputs, take a product, add the previous product to the accumulator and store a result (SCU User's Manual 4.5). Packing these fields is where SCU DSP code gains its speed.

### Memories

| Memory | Size | Access |
| --- | --- | --- |
| Program RAM | 256 words of 32 bits | Executed from address 0 to 255. The SH-2 writes it through the program RAM data port, or a DSP DMA writes it (SCU User's Manual 2.3, 4.4). |
| Data RAM 0 to 3 | 4 banks of 64 words of 32 bits | Addressed by CT0 to CT3. The SH-2 reads and writes them through the data RAM ports while the DSP is stopped (SCU User's Manual 2.3, 3.3). |
| External memory | Work RAM and other D0-bus space | Reached only by the DMA instruction, through RA0 (reads) and WA0 (writes). |

### Registers

| Register | Width | Purpose |
| --- | --- | --- |
| PC | 8 bits | Program counter. |
| TOP | 8 bits | Loop and return address for BTM. |
| LOP | 12 bits | Loop counter for BTM and LPS. |
| CT0 to CT3 | 6 bits each | Address inside data RAM bank 0 to 3. An `mcN` operand uses CTN and then adds 1. |
| RX, RY | 32 bits each | Multiplier inputs. RX loads from the X bus, RY from the Y bus. |
| P (PH:PL) | 48 bits | Product register: PH is the upper 16 bits, PL the lower 32. Also ALU input B. |
| A (ACH:ACL) | 48 bits | Accumulator: ACH is the upper 16 bits, ACL the lower 32. Also ALU input A. |
| ALU | 48 bits | The ALU output of the current word. `mov alu,a` copies it into A; `all` and `alh` read A. |
| RA0 | 32 bits | External read address for DMA, in 4-byte units. |
| WA0 | 32 bits | External write address for DMA, in 4-byte units. |
| Flags | S, Z, C, V, T0 | Sign, zero, carry, overflow, and T0 ("DMA in progress"). |

The register list follows SCU User's Manual 4.1. RA0 and WA0 count 32-bit words, so an SH-2 byte address must be shifted right 2 bits before it goes into either register (SCU User's Manual 4.1).

### Arithmetic units

The multiplier takes RX times RY, 32 bits by 32 bits, and keeps the low 48 bits of the 64-bit product (SCU User's Manual 4.1). The simulator treats both inputs as signed; whether the upper 16 bits match a signed multiply on hardware is unverified.

The ALU does 32-bit logic, add, subtract and shift operations on ACL and PL, and one 48-bit add, AD2, on A and P (SCU User's Manual 4.1, 4.5).

### Buses

The X bus feeds RX and P from data RAM. The Y bus feeds RY and A from data RAM. The D1 bus moves a short immediate or a data RAM word or the accumulator into a register or data RAM. The D0 bus connects the DSP's DMA channel to the rest of the Saturn. The SCU User's Manual 4.1 gives the X and Y buses a 14 MHz clock and the D0 bus 28 MHz.

### Control ports on the main CPU side

The SH-2 controls the DSP through four 32-bit ports (SCU User's Manual 1.3, 3.3):

| Address | Port | Use |
| --- | --- | --- |
| `0x25FE0080` | Program control port | Start, stop, single step, set PC, read flags. |
| `0x25FE0084` | Program RAM data port | Write-only. Each write stores one program word and advances the program RAM address. |
| `0x25FE0088` | Data RAM address port | Bits 7 to 6 pick the bank, bits 5 to 0 the word. |
| `0x25FE008C` | Data RAM data port | Each access reads or writes one data RAM word and advances the address. |

Bits of the program control port, as SCU User's Manual 3.3 lists them:

| Bit | Name | Direction | Meaning |
| --- | --- | --- | --- |
| 26 | PR | Write | Resumes a paused program. |
| 25 | EP | Write | Pauses a running program. |
| 23 | T0 | Read | 1 while a DSP DMA runs. |
| 22 | S | Read | Sign flag. |
| 21 | Z | Read | Zero flag. |
| 20 | C | Read | Carry flag. |
| 19 | V | Read | Overflow flag; reading the port clears it. |
| 18 | E | Read | Set by ENDI; reading the port clears it. |
| 17 | ES | Write | Runs one step while the program is stopped. |
| 16 | EX | Read and write | Write 1 to start, 0 to stop; reads 1 while running. |
| 15 | LE | Write | Loads bits 7 to 0 into PC. Ignored while running. |
| 7 to 0 | P7 to P0 | Read and write | Program RAM address: start address on write, stop address on read. |

## Getting started

### Build and run srldspc

`modules_extra/srldsp/tool/srldspc.sh` builds `srldspc` on first use with the host `g++` (C++20) and `gcc`, then runs it. The build goes to `$SRLDSPC_CACHE`, or `${TMPDIR:-/tmp}/srldspc` when that variable is unset, never into the source tree.

```
cd modules_extra/srldsp/tool
./srldspc.sh check  prog.udsp                 # assemble and check
./srldspc.sh build  prog.udsp -o build/       # prog.bin, prog.lst, prog.udsp.h
./srldspc.sh run    prog.udsp [run options]   # simulate
./srldspc.sh disasm prog.bin [-o prog.asm]    # words back to source
./srldspc.sh report prog.udsp                 # word count by instruction kind
```

The file extension picks the SCU dialect: `.udsp` and `.asm` files go to the SCU tools, and `disasm` takes a `.bin` file of big-endian words. `srldspc` passes a plain `.asm` file to the assembler unchanged, so existing scu-dsp-asm sources such as `winder.asm` work as they are.

| Option | Commands | Effect |
| --- | --- | --- |
| `-D NAME=VALUE` | all | Overrides `const NAME`. |
| `-q` | all | Hides warnings. |
| `-o DIR` or `-o FILE` | build, disasm | Output directory for `build`, output file for `disasm`. |
| `--mem BASE[:BYTES]` | run | Simulated memory. Default `0x06000000:0x100000`, 1 MiB of high work RAM. |
| `--load ADDR:FILE` | run | Copies a file into simulated memory before the run. |
| `--dump ADDR:BYTES:FILE` | run | Writes simulated memory to a file after the run. |
| `--ram BANK:START:COUNT` | run | Prints data RAM words after the run. |
| `--max N` | run | Stops after N executed words. Default 10,000,000. |

### A first program

This program stores two constants in data RAM 0, adds them, and writes the sum to data RAM 1:

```
// Adds two constants and leaves the sum in RAM1[0].
const A_VALUE = 1200;
const B_VALUE = 34;
asm {
        mov 0,ct0
        mvi A_VALUE,mc0         ; RAM0[0] = 1200, CT0 = 1
        mvi B_VALUE,mc0         ; RAM0[1] = 34, CT0 = 2
        mov 0,ct0
        mov mc0,a               ; ACL = 1200
        mov mc0,p               ; PL = 34
        add  mov alu,a          ; A = ACL + PL
        mov 0,ct1
        mov all,mc1             ; RAM1[0] = 1234
        end
}
```

Save it as `first.udsp`, then check and simulate it:

```
$ ./srldspc.sh check first.udsp
first.udsp: ok, 10 of 256 words
$ ./srldspc.sh run first.udsp --ram 1:0:1
first.udsp: 10 instructions, 0 DMA words, ended with END
ram1[0] = 1234 (0x000004d2)
$ ./srldspc.sh run first.udsp -D B_VALUE=66 --ram 1:0:1
first.udsp: 10 instructions, 0 DMA words, ended with END
ram1[0] = 1266 (0x000004f2)
```

The `run` count is one per executed word. It includes delay slots and repeated words and does not include DMA time.

### Build outputs

`build` writes three files. `first.bin` holds the words, big-endian, as the SH-2 sees them. `first.lst` lists the word index, hex word, disassembly and source line of each word. `first.udsp.h` defines `SRLDSP_FIRST_WORDS`, one `FIRST_<NAME>` per `const` as a `long long` literal, the words in `SRLDSP_FIRST_CODE[]`, and `SRLDSP_FIRST`, a `SrlDspImage` with target `SRLDSP_TARGET_SCU` for `SrlDsp::Scu::Run`. The prefix is the file name in upper case, with characters other than letters and digits changed to `_`.

### Load it from the Saturn side

Include `first.udsp.h` after `<srl.hpp>` and `<srldsp/srldsp_scu.hpp>`, then call `SrlDsp::Scu::Run(SRLDSP_FIRST)`. It loads the program, starts it at word 0 and waits for END. [Saturn integration](#saturn-integration) covers buffers and address patches.

## Assembly language reference

### File layout

A `.udsp` file contains `const` statements and `asm { }` blocks, in any order, with `//` comments between them. Every other statement is refused with "unknown statement". A file needs at least one `asm` block. Several `asm` blocks are joined in file order into one program.

The front end rewrites each `const` line as an assignment for the assembler and copies the `asm` blocks out verbatim, keeping line numbers, so assembler errors point at the `.udsp` line.

#### DIRECTIVE: const

__Syntax:__ `const NAME = expression;`

__Description:__ Defines an integer constant. The expression accepts `+ - * / % << >> & | ^ ~`, parentheses, decimal, `0x` hex, `0b` binary, `$` hex, and the names of earlier constants and `-D` values. The constant is visible inside every `asm` block and appears in the generated header as `#define PREFIX_NAME`.

__Note:__ The name must not be an assembler keyword. `const X = 1;` and `const C = 1;` fail with "it is not legal to assign a value to a keyword", because `x` is a bus operand and `c` a condition code. The full keyword list is in [Appendix A](#appendix-a-opcode-table).

> __Note:__ Precedence differs between `const` expressions and expressions inside `asm`. `const K = 1+2<<3;` gives 24 (C-like order), and `mvi 1+2<<3,rx` gives 17 because scu-dsp-asm binds `<<` tighter than `+` (`grammar.txt`). The SEGA assembler manual (ST-240-A section 3) uses the C-like order. Use parentheses in `asm` blocks.

#### DIRECTIVE: asm

__Syntax:__ `asm { source }`

__Description:__ Holds scu-dsp-asm source. Inside the block, `;` starts a comment that runs to the end of the line, and braces inside comments are ignored. `//` comments are not allowed inside the block.

#### DIRECTIVE: labels

__Syntax:__ `NAME:` at the start of a line, alone or before an instruction.

__Description:__ Gives the address of the next word. Labels work as jump targets and as immediates, as in `mov LOOP,top`.

> __Note:__ In this toolchain, labels and constant names are case-sensitive: `LOOP:` does not match `jmp loop`. Keywords are not case-sensitive. SEGA's assembler treats labels as case-insensitive (ST-240-A section 3); the repo code is what applies here.

#### DIRECTIVE: assignment inside asm

__Syntax:__ `NAME = expression` or `NAME equ expression`

__Description:__ Defines an assembler symbol inside an `asm` block, as the udiv and winder sources do. These symbols are not exported to the header and `-D` does not override them.

> __Note:__ SEGA's assembler also has `ORG`, `ENDS`, `IF`, `IFDEF`, `ELSE`, `ENDIF` and `$` for the current address (ST-240-A section 4 and its addendum). scu-dsp-asm refuses `org` and does not support the others. Programs always start at word 0.

#### Numbers and immediates

Inside `asm`, numbers are decimal, `$` or `0x` hex, and `%` or `0b` binary. A leading `#` and a trailing `:` on an immediate are ignored, so `mvi #3:,rx` is the same as `mvi 3,rx` (scu-dsp-asm `README.rst`).

#### The -D option

`-D NAME=VALUE` replaces the value of `const NAME` and makes `NAME` usable in later `const` expressions. It does not create an assembler symbol by itself: with no `const NAME` in the file, `mvi NAME,rx` fails with "undefined identifier". The value is read as a floating-point number and truncated to an integer.

### Diagnostics

Messages have the form `file:line:col: error: text` or `file:line:col: warning: text`. A run with errors exits with status 1 and doesn't write any output files. [Appendix C](#appendix-c-checker-errors-and-warnings) lists every message.

## Instruction reference

The top bits of a word select its class:

| Bits 31 to 27 | Class |
| --- | --- |
| `00xxx` | Operation (ALU, X bus, Y bus, D1 bus) |
| `10xxx` | MVI, load immediate |
| `1100x` | DMA |
| `1101x` | JMP |
| `11100` | BTM |
| `11101` | LPS |
| `11110` | END |
| `11111` | ENDI |

Class `01` is invalid. The checker refuses any word that the disassembler cannot name.

### Operation words

An operation word has four independent fields: ALU in bits 29 to 26, X bus in bits 25 to 20, Y bus in bits 19 to 14, and D1 bus in bits 13 to 0 (SCU User's Manual 4.5). The ALU and D1 fields take one operation each. The X field takes one RX load and one P operation, and the Y field one RY load and one A operation. Write them on one line, in any order, separated by spaces. The assembler reports "conflict" when two operations claim the same field, as in `add sub` or `mov m0,x mov m1,x`.

Each field reads the registers as they were before the word. The one exception is `mov alu,a`, which copies the ALU result of the same word. A word with no operations is `nop`.

#### INSTRUCTION: NOP

__Syntax:__ `nop`

__Encoding:__ `0x00000000`. Inside an operation word, `nop` doesn't set any field.

__Description:__ Does nothing for one word. The assembler accepts any number of `nop` mnemonics on a line and ignores them, so `nop nop mov mul,p` is just `mov mul,p`.

__Flags:__ Unchanged.

#### INSTRUCTION: AND, OR, XOR

__Syntax:__ `and`, `or`, `xor`

__Encoding:__ ALU field (bits 29 to 26) `0001`, `0010`, `0011`.

__Operation:__ ALU = ACL AND PL, ACL OR PL, ACL XOR PL.

__Flags:__ S from bit 31 of the result, Z if the 32-bit result is 0, C cleared (SCU User's Manual 4.5).

#### INSTRUCTION: ADD

__Syntax:__ `add`

__Encoding:__ ALU field `0100`.

__Operation:__ ALU = ACL + PL, 32 bits.

__Flags:__ S, Z from the 32-bit result. C is the carry out of bit 31.

> __Note:__ SCU User's Manual 4.5 also lists a V (overflow) flag for ADD, SUB and AD2. The simulator does not model V.

#### INSTRUCTION: SUB

__Syntax:__ `sub`

__Encoding:__ ALU field `0101`.

__Operation:__ ALU = ACL - PL, 32 bits.

__Flags:__ S, Z from the result. In the simulator, C is set when ACL is less than PL as unsigned numbers (a borrow). SCU User's Manual 4.5 only says "carry"; the borrow reading is unverified.

#### INSTRUCTION: AD2

__Syntax:__ `ad2`

__Encoding:__ ALU field `0110`.

__Operation:__ ALU = A + P, 48 bits.

__Flags:__ S, Z and C from the 48-bit result.

#### INSTRUCTION: SR

__Syntax:__ `sr`

__Encoding:__ ALU field `1000`.

__Operation:__ Shifts ACL right 1 bit. Bit 31 keeps its value (arithmetic shift). C gets the old bit 0.

__Flags:__ S, Z from the result, C as above.

#### INSTRUCTION: RR

__Syntax:__ `rr`

__Encoding:__ ALU field `1001`.

__Operation:__ Rotates ACL right 1 bit. C gets the old bit 0.

#### INSTRUCTION: SL

__Syntax:__ `sl`

__Encoding:__ ALU field `1010`.

__Operation:__ Shifts ACL left 1 bit, bit 0 becomes 0. C gets the old bit 31.

#### INSTRUCTION: RL

__Syntax:__ `rl`

__Encoding:__ ALU field `1011`.

__Operation:__ Rotates ACL left 1 bit. C gets the old bit 31.

#### INSTRUCTION: RL8

__Syntax:__ `rl8`

__Encoding:__ ALU field `1111`.

__Operation:__ Rotates ACL left 8 bits. C gets the old bit 24.

> __Note:__ For the 32-bit operations, the simulator keeps ACH in the upper 16 bits of the ALU result, so `mov alu,a` leaves ACH unchanged. The real state of ACH after a 32-bit operation is unverified (`docs/scu-sim.md`, "Not covered").

#### INSTRUCTION: MOV s,X

__Syntax:__ `mov s,x` with s one of `m0`-`m3`, `mc0`-`mc3`

__Encoding:__ Bit 25 = 1; X source in bits 22 to 20 (bit 22 = increment, bits 21 to 20 = bank).

__Operation:__ RX = RAM[bank][CT]. With `mcN`, CTN increases by 1.

#### INSTRUCTION: MOV MUL,P

__Syntax:__ `mov mul,p`

__Encoding:__ Bits 24 to 23 = `10`.

__Operation:__ P = RX times RY, low 48 bits, using RX and RY as they were before this word.

#### INSTRUCTION: MOV s,P

__Syntax:__ `mov s,p`

__Encoding:__ Bits 24 to 23 = `11`; source in bits 22 to 20.

__Operation:__ PL = RAM word; PH gets the sign extension (SCU User's Manual 4.5).

> __Note:__ `mov s,x` and `mov s,p` share one source field. `mov mc0,x mov mc1,p` assembles without an error into `mov mc1,x mov mc1,p`: the two source codes are ORed. The checker does not catch this. Use the same source for both, or split the word.

#### INSTRUCTION: MOV s,Y

__Syntax:__ `mov s,y`

__Encoding:__ Bit 19 = 1; Y source in bits 16 to 14.

__Operation:__ RY = RAM word.

#### INSTRUCTION: CLR A

__Syntax:__ `clr a`

__Encoding:__ Bits 18 to 17 = `01`.

__Operation:__ A = 0, all 48 bits.

#### INSTRUCTION: MOV ALU,A

__Syntax:__ `mov alu,a`

__Encoding:__ Bits 18 to 17 = `10`.

__Operation:__ A = the ALU output of this same word. With no ALU operation in the word, the simulator copies the ALU output of the last word that had one.

#### INSTRUCTION: MOV s,A

__Syntax:__ `mov s,a`

__Encoding:__ Bits 18 to 17 = `11`; source in bits 16 to 14.

__Operation:__ ACL = RAM word; ACH gets the sign extension (SCU User's Manual 4.5).

> __Note:__ `mov s,y` and `mov s,a` share one source field, with the same silent OR as the X bus.

#### INSTRUCTION: MOV imm,d

__Syntax:__ `mov imm,d` with d one of `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `top`, `ct0`-`ct3`

__Encoding:__ Bits 13 to 12 = `01`; destination in bits 11 to 8; immediate in bits 7 to 0.

__Operation:__ d = the 8-bit immediate, sign-extended (SCU User's Manual 4.5 calls it signed 8-bit data). A write to `mcN` stores at CTN and then adds 1 to CTN. A write to CTN replaces any increment of CTN in the same word.

> __Note:__ The assembler accepts 0 to 255 and stores the low 8 bits, so `mov 200,lop` sets LOP to 0xFC8 (4040) in the simulator, and the loop runs 4041 times. Values from 128 to 255 are negative to the DSP. Use `mvi` for counts above 127. A negative immediate below -128 wraps without an error: `mov -200,rx` assembles as `mov 56,rx`.

#### INSTRUCTION: MOV s,d

__Syntax:__ `mov s,d` with s one of `m0`-`m3`, `mc0`-`mc3`, `all`, `alh`, and d as for `mov imm,d`

__Encoding:__ Bits 13 to 12 = `11`; destination in bits 11 to 8; source in bits 3 to 0 ([Appendix B](#appendix-b-bit-field-table)).

__Operation:__ d = source. `all` is ACL, the low 32 bits of A. `alh` is the upper 16 bits of A; the simulator sign-extends them to 32 bits (unverified). Both read A as it was before the word.

__Example:__ `mov mc0,mc1` copies one word from bank 0 to bank 1 and advances both counters.

### Load immediate

#### INSTRUCTION: MVI

__Syntax:__ `mvi imm,d` with d one of `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `pc`

__Encoding:__ Bits 31 to 30 = `10`; destination in bits 29 to 26 ([Appendix B](#appendix-b-bit-field-table)); bit 25 = 0; immediate in bits 24 to 0.

__Description:__ Loads a 25-bit immediate, sign-extended to 32 bits (SCU User's Manual 4.5). `mvi imm,pc` is a jump: the next word runs as a delay slot, and TOP is set to the address of that delay slot, which is what makes subroutine calls work (SCU User's Manual 4.4, 4.5).

__Flags:__ Unchanged.

> __Note:__ The assembler accepts 0 to 33,554,431 and negative values. The DSP sees bit 24 as the sign, so positive values above 16,777,215 turn negative: `mvi 33554431,pl` loads -1. MVI cannot load `ct0`-`ct3` or `top`; use `mov`.

#### INSTRUCTION: MVI (conditional)

__Syntax:__ `mvi imm,d,cond`

__Encoding:__ Bit 25 = 1; condition in bits 24 to 19; immediate in bits 18 to 0, sign-extended.

__Description:__ Loads the immediate only if the condition holds. With `pc` as the destination it is a conditional call or jump.

__Example:__ `mvi 0,mc0,s` stores 0 only when the last ALU result was negative. See [Branches and conditional loads](#branches-and-conditional-loads).

### Condition codes

The condition field is 6 bits: bit 24 selects the sense, bits 22 to 19 select the flags T0, C, S, Z. In the simulator the condition holds when "any selected flag is set" equals bit 24.

| Code | Bits 24 to 19 | Holds when |
| --- | --- | --- |
| `z` | `100001` | Z = 1 |
| `nz` | `000001` | Z = 0 |
| `s` | `100010` | S = 1 |
| `ns` | `000010` | S = 0 |
| `c` | `100100` | C = 1 |
| `nc` | `000100` | C = 0 |
| `t0` | `101000` | T0 = 1 (DMA running) |
| `nt0` | `001000` | T0 = 0 |
| `zs` | `100011` | Z = 1 or S = 1 |
| `nzs` | `000011` | Z = 0 and S = 0 |

> __Note:__ SCU User's Manual 4.2 describes JMP NZS as taken when either flag is 0, and MVI NZS as taken when both are 0. The simulator uses "both are 0" for both, which matches the encoding.

### DMA

#### INSTRUCTION: DMA, DMAH

__Syntax:__

```
dma[add]  d0,ram,count       ; external memory to data or program RAM
dma[add]  ram,d0,count       ; data RAM to external memory
dmah[add] d0,ram,count       ; the same, with RA0 or WA0 held
dmah[add] ram,d0,count
```

`add` is one of `0 1 2 4 8 16 32 64`; `ram` is `mc0`-`mc3`, or `prg` as a destination; `count` is an immediate from 0 to 255, or a RAM operand `m0`-`m3` or `mc0`-`mc3`.

__Encoding:__ Bits 31 to 28 = `1100`; add code in bits 17 to 15; bit 14 = hold; bit 13 = count from RAM; bit 12 = direction (0: D0 to RAM, 1: RAM to D0); RAM in bits 10 to 8; count in bits 7 to 0, or a RAM operand in bits 2 to 0. Field values are in [Appendix B](#appendix-b-bit-field-table).

__Description:__ Moves `count` 32-bit words between external memory at RA0 (reads) or WA0 (writes) and the data RAM bank at CTN. CTN advances once per word. Without `h`, RA0 or WA0 advances when the transfer ends; with `h`, it keeps its starting value. The DMA runs in parallel with the program and sets T0 until it ends (SCU User's Manual 4.3).

__Flags:__ T0 is 1 while the transfer runs.

> __Note:__ `dma` and `dmah` without an add number assemble as `dma2` and `dmah2`. SCU User's Manual 4.5 says the default is 1; scu-dsp-asm follows `dspasm.exe` instead (`README.rst`). The repo code is what this toolchain does.

> __Note:__ The data RAM operand must be written `mcN`. `dma d0,m0,4` is refused, though SEGA's assembler accepts it and SCU User's Manual 4.5 lists M0-M3 (`README.rst`).

> __Note:__ Add codes are disputed. The simulator steps the external address 0 words for code 0, 1 word for codes 1 and 2, and 2^(code-2) words for codes 3 to 7, with a note for any code other than 0 or 2; only 0 and 2 are validated. `README.rst` gives a different, direction-dependent table, and SCU User's Manual 4.5 shows a one-bit add field for DMAH from D0. Use code 2 (`dma`, `dmah`) for consecutive words and `dma0` for a fixed address.

#### INSTRUCTION: DMA to program RAM

__Syntax:__ `dma d0,prg,count`

__Description:__ Loads program words from external memory. SCU User's Manual 4.4 shows it followed by `mvi imm,pc` to start the new code. The simulator stops with "DMA into program RAM is not supported by the simulator".

### Jumps, loops and end

#### INSTRUCTION: JMP

__Syntax:__ `jmp target` or `jmp cond,target`

__Encoding:__ Bits 31 to 28 = `1101`; bit 25 = conditional; condition in bits 24 to 19; target in bits 7 to 0.

__Description:__ Jumps to `target` after one delay slot: the word after the JMP always runs, whether or not the jump is taken (SCU User's Manual 4.3).

__Flags:__ Unchanged.

> __Note:__ The assembler accepts targets above 255 and writes the extra bits into the reserved field, and the checker reads only bits 7 to 0. `jmp 258` passes the checker as `jmp 2`. Keep targets to labels.

> __Note:__ In the simulator, JMP leaves TOP unchanged. SCU User's Manual 4.1 says jumps and subroutine execution store an address in TOP; for JMP this is unverified.

#### INSTRUCTION: BTM

__Syntax:__ `btm`

__Encoding:__ `0xE0000000`.

__Description:__ If LOP is not 0, decrements LOP and jumps to TOP after a delay slot. If LOP is 0, does nothing. A loop body that ends in BTM runs LOP+1 times. BTM also returns from a subroutine called with `mvi imm,pc` when LOP is 1 (SCU User's Manual 4.4).

#### INSTRUCTION: LPS

__Syntax:__ `lps`

__Encoding:__ `0xE8000000`.

__Description:__ Repeats the next word LOP+1 times, decrementing LOP to 0 (SCU User's Manual 4.4, 4.5). The repeated word should be an operation word; the checker warns when it is a jump, BTM, LPS, END, ENDI or DMA.

#### INSTRUCTION: END

__Syntax:__ `end`

__Encoding:__ `0xF0000000`.

__Description:__ Stops the program and clears EX. A DMA that is still running continues to completion (SCU User's Manual 4.3).

#### INSTRUCTION: ENDI

__Syntax:__ `endi`

__Encoding:__ `0xF8000000`.

__Description:__ Like END, and also sets the E flag, which raises the DSP end interrupt (SCU User's Manual 3.3). `SRL::SCU::DSP::CheckEnd()` waits for that interrupt, so it only works with ENDI.

## Programming guide

### Timing rules in one place

These rules come from the simulator (`docs/scu-sim.md`) and SCU User's Manual 4.3 and 4.4.

1. Every operand in an operation word reads the state before the word. `mov alu,a` is the exception: it takes the ALU result of the same word.
2. `mov mul,p` multiplies RX and RY as they stood before the word. A word that loads RX and RY and a following word that does `mov mul,p` is the shortest multiply.
3. JMP, `mvi imm,pc` and BTM run the next word before the jump takes effect. The checker refuses a jump, BTM, `mvi ...,pc` or LPS in that delay slot.
4. Several `mcN` reads of the same bank in one word add 1 to CTN once. A D1 write to CTN in the same word replaces that increment.
5. A flag keeps its value until the next word with an ALU operation.

The delay slot runs even when the jump is taken:

```
// The delay slot runs even when the jump is taken.
asm {
        mov 0,ct0
        jmp SKIP
        mov 1,mc0           ; delay slot: runs
        mov 2,mc0           ; skipped
SKIP:   mov 3,mc0
        end
}
```

`run --ram 0:0:3` prints 1, 3, 0.

### Data flow through P, RX, RY and A

Two paths feed the ALU. On the multiply path, the X and Y buses load RX and RY from data RAM, then `mov mul,p` puts the product in P. On the load path, `mov s,p` and `mov s,a` put a data RAM word straight into P or A. The ALU combines A and P, and `mov alu,a` writes the result back to A. Results leave through the D1 bus with `mov all,mcN`, and DMA moves data RAM to work RAM. To accumulate products, clear A, then repeat `ad2 mov alu,a` while `mov mul,p` brings in the next product.

### Fixed-point conventions

Every number is an integer, and you pick the scaling. Two scalings need no extra shifts:

- Integer times integer: the product is in P, and `all` gives its low 32 bits.
- A Q32 fraction times an integer: the integer part of the product is in bits 47 to 32, which `alh` reads.

A 16.16 by 16.16 product keeps its useful bits in 47 to 16, which no single register reads, so it needs shifts or rotates. MVI holds 24 bits plus sign, so the constant below is built with a rotate:

```
// Multiplies 1000 by 0.25 held as a Q32 fraction; ALH holds the integer part of the product.
const QUARTER = 1 << 22;            // 0.25 * 2^32 is 2^30; MVI cannot hold it, so load 2^22 and rotate
asm {
        clr a
        mvi QUARTER,pl
        add  mov alu,a              ; A = 2^22
        rl8  mov alu,a              ; A = 2^30, 0.25 in Q32
        mov all,rx
        mov 0,ct0
        mvi 1000,mc0                ; RAM0[0] = 1000
        mov 0,ct0
        mov mc0,y                   ; RY = 1000, CT0 = 1
        mov mul,p  clr a            ; P = 1000 * 2^30
        ad2  mov alu,a
        mov alh,mc0                 ; RAM0[1] = bits 47-32 = 250
        end
}
```

`run --ram 0:0:2` prints 1000 and 250.

### Multiply-accumulate with LPS

This dot product overlaps three stages in one repeated word: load the next pair, take the previous product, add the product before that.

```
// Dot product of four pairs: RAM0[0..3] times RAM1[0..3], sum in RAM2[0].
const N = 4;
asm {
        mov 0,ct0
        mov 0,ct1
        mvi 2,mc0
        mvi 3,mc0
        mvi -4,mc0
        mvi 5,mc0
        mvi 10,mc1
        mvi 20,mc1
        mvi 30,mc1
        mvi 40,mc1
        mov 0,ct0
        mov 0,ct1
        mov 0,ct2
        mov mc0,x  mov mc1,y                        ; RX, RY = pair 0
        mov mc0,x  mov mul,p  mov mc1,y  clr a      ; P = pair 0 product; load pair 1
        mov N-3,lop
        lps                                         ; next word runs N-2 times
        ad2  mov mc0,x  mov mul,p  mov mc1,y  mov alu,a
        ad2  mov mul,p  mov alu,a                   ; add product N-2
        ad2  mov alu,a                              ; add product N-1
        mov all,mc2
        end
}
```

`run --ram 2:0:1` prints 160 (2 x 10 + 3 x 20 - 4 x 30 + 5 x 40). The loop reads pairs 2 to N-1, so LOP is N-3, N must be at least 3, and the last two products drain after the loop.

### Loops with BTM

BTM loops over several words. Set LOP to the count minus 1 and TOP to the first word of the body, then end the body with BTM and its delay slot. `tests/good/scale.udsp` uses this form; see [Worked example: scale.udsp](#worked-example-scaleudsp).

### Branches and conditional loads

Only ALU operations set flags. To test a value, bring it into the ALU first. This program clamps a negative value to zero:

```
// Clamps RAM0[0] to zero when it is negative, with a conditional MVI.
const VALUE = -5;
asm {
        mov 0,ct0
        mvi VALUE,mc0
        mov 0,ct0
        mov m0,p  clr a         ; P = RAM0[0], sign-extended; A = 0
        ad2  mov alu,a          ; A = 0 + P; S is set if the value is negative
        mvi 0,mc0,s             ; store 0 only when S is set
        end
}
```

`run --ram 0:0:1` prints 0; with `-D VALUE=9` it prints 9. To compare x and y, put x in ACL and y in PL, run `sub`, and branch on `z`, `s`, `zs` or `nzs`.

### Subroutines

The DSP has no call instruction. A call is `mvi target,pc` with LOP set to 1, and the return is BTM (SCU User's Manual 4.4). The word after the MVI runs twice: once as the delay slot before the call, and again when BTM returns to it.

```
// Calls a subroutine with MVI to PC and returns with BTM.
asm {
        jmp MAIN
        nop
DOUBLE: mvi 21,pl               ; subroutine: RAM0[CT0] = 2 * 21
        clr a
        add  mov alu,a
        sl   mov alu,a
        mov all,mc0
        btm                     ; LOP is 1: return to TOP once
        nop                     ; delay slot of BTM
MAIN:   mov 0,ct0
        mvi 1,lop
        mvi DOUBLE,pc           ; TOP = the next word
        nop                     ; runs before the call and again after the return
        end
}
```

`run` reports 15 executed words for 14 program words, because the `nop` after the call runs twice. A BTM loop inside a subroutine overwrites the TOP and LOP that the return needs, and the DSP can't read either register back.

### Division

The SCU DSP has no divide instruction (SCU User's Manual 4.2). `modules_extra/scudsp/tools/sega/udiv.asm` divides unsigned integers by shift and subtract: it doubles the divisor and a partial quotient until the divisor would pass the dividend, adds the partial quotient to the result, subtracts, and repeats on the remainder with `jmp DIVIDE`. It is entered with the call pattern above and returns with BTM.

```
$ ./srldspc.sh run ../../scudsp/tools/sega/udiv.asm --ram 1:1:1 -q
../../scudsp/tools/sega/udiv.asm: 199 instructions, 3 DMA words, ended with END
ram1[1] = 13 (0x0000000d)
```

649 / 49 = 13. The test suite runs seven dividend and divisor pairs this way. The cost depends on the operands, so time it in the simulator before you put it in a frame budget. The checker warns that udiv's last word is BTM.

### DMA use

A DMA needs three things set first: CTN for the data RAM side, RA0 or WA0 for the external side, and a count of 64 words or fewer. The checker warns when an immediate count is above 64, because CTN wraps and overwrites the start of the bank.

On hardware, the DMA runs alongside the program and T0 stays 1 until it ends (SCU User's Manual 4.3). SEGA's assembler addendum waits with `jmp t0,label` before it uses the data. The simulator finishes every DMA at once and never sets T0, so such a loop exits on the first pass, and a missing wait never shows up in `run`. Whether a program can read a bank while a DMA writes it is unverified.

An END does not stop a running DMA (SCU User's Manual 4.3). `SrlDsp::Scu::IsRunning` checks both EX and T0, so the SH-2 waits for a trailing DMA too.

### Worked example: scale.udsp

`tests/good/scale.udsp` multiplies 16 words in work RAM by 3, in place:

```
// Multiplies 16 words in work RAM by 3, in place. The SH-2 patches ADDR (the byte address divided by 8, the same trick
// winder uses) before the program is loaded; the default is the start of high work RAM.
const COUNT = 16;
const SCALE = 3;
const ADDR = 0xC00000;

asm {
        clr a
        mvi ADDR,pl
        add     mov alu,a           ; A = ADDR
        sl      mov alu,a           ; A = ADDR * 2, a word address
        mov all,ra0
        mov all,wa0
        mov 0,ct0
        dmah2 d0,mc0,COUNT          ; RAM0 = the words, RA0 stays
        mov 0,ct0
        mov 0,ct1
        mvi SCALE,rx
        mov COUNT-1,lop
        mov LOOP,top
LOOP:   mov mc0,y
        mov mul,p   clr a
        ad2         mov alu,a
        mov all,mc1
        btm
        nop                         ; delay slot of BTM
        mov 0,ct1
        dmah2 mc1,d0,COUNT          ; RAM1 back to the same words
        end
}
```

The address arrives divided by 8 because MVI holds 25 signed bits: high work RAM at `0x06000000` divided by 4 is `0x1800000`, which has bit 24 set and would load as negative. Divided by 8 it is `0xC00000`, and one `sl` turns it into the word address that RA0 and WA0 need. The loop body is four words plus BTM and its delay slot, and it runs COUNT times. The `dmah2` keeps RA0 and WA0, so the output goes back over the input. The program does not wait for T0 after the first DMA; that is safe in the simulator and unverified on hardware.

```
$ ./srldspc.sh run ../tests/good/scale.udsp --load 0x06000000:in.bin --dump 0x06000000:64:out.bin
../tests/good/scale.udsp: 112 instructions, 32 DMA words, ended with END
```

With `in.bin` holding 1 to 16 as big-endian words, `out.bin` holds 3 to 48.

### Worked example: the winder prologue

`modules_extra/winder/asm/winder.asm` takes four buffer addresses from the SH-2. The first five words of the listing:

```
   0  0x00001d00  mov 0,ct1
   1  0x84c00800  mvi 12584960,mc1
   2  0x84c00800  mvi 12584960,mc1
   3  0x84c00800  mvi 12584960,mc1
   4  0x84c00800  mvi 12584960,mc1
```

Words 1 to 4 are placeholders: `0x84` is MVI to `mc1`, and `0xC00800` is byte address `0x06004000` divided by 8. Before loading, the SH-2 replaces the low 25 bits of each with a buffer address divided by 8; `scu_winder_test.cpp` does exactly this with `0x84000000 | (addr >> 3)`. The program then reads each address back with `mov mc1,a`, doubles it with `sl mov alu,a`, and keeps it in bank 3 or moves it into RA0.

`tests/run_tests.sh` checks that `srldspc build` of `winder.asm` and `winder2.asm` gives the same words as `modules_extra/winder/INC/winder_dsp.h` (251 and 233 words), and that disassembling and rebuilding gives the same words again. `scu_winder_test.cpp` then runs both programs in the simulator against a C model, 1000 random cases each.

## Saturn integration

`<srldsp/srldsp_scu.hpp>` loads and starts images that `srldspc build` produces. Include it after `<srl.hpp>`. It wraps `SRL::SCU::DSP` from `saturnringlib/srl_scu.hpp`. It has not run on hardware or an emulator.

#### FUNCTION: SrlDsp::Scu::Run

__Syntax:__ `bool Run(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0, bool wait = true)`

__Description:__ Calls `Load`, then `Start(0)`, then, if `wait` is true, spins until `IsRunning()` returns false. Returns `false` if `Load` refused the image. `srlDspScuRun` is the same function under the plan's name.

#### FUNCTION: SrlDsp::Scu::Load

__Syntax:__ `bool Load(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0)`

__Description:__ Copies the image to program RAM from word 0 with `SRL::SCU::DSP::LoadProgram`, then writes each patch word over its slot. Returns `false` and loads nothing if the target is not `SRLDSP_TARGET_SCU`, the size is 0, not a multiple of 4 or above 1024 bytes, or a patch index is outside the program.

#### FUNCTION: SrlDsp::Scu::AddressPatch

__Syntax:__ `bool AddressPatch(const SrlDspImage& image, uint16_t word, const void* buffer, Patch& patch)`

__Description:__ Builds a patch that puts `buffer`'s address divided by 8 into the immediate of an unconditional MVI at index `word`, keeping its destination. Returns `false` if the word is not an unconditional MVI, is outside the image, or `buffer` fails `Usable()`.

__Note:__ Find the word index in the `.lst` file. In `scale.udsp`, `mvi ADDR,pl` is word 1.

#### FUNCTION: SrlDsp::Scu::Usable

__Syntax:__ `bool Usable(const void* pointer)`

__Description:__ True if the address is 8-byte aligned and inside high work RAM, `0x06000000` to `0x060FFFFF`. Cache-through addresses (`0x2xxxxxxx`) pass; the alias bits are dropped.

#### FUNCTION: SrlDsp::Scu::Start

__Syntax:__ `void Start(uint8_t entry = 0)`

__Description:__ Starts the loaded program at `entry`. It calls `SRL::SCU::DSP::Start`, which writes EX, LE and the address to the program control port.

#### FUNCTION: SrlDsp::Scu::IsRunning

__Syntax:__ `bool IsRunning()`

__Description:__ True while bit 16 (EX) or bit 23 (T0) of the program control port is set. Use it for programs that end with END. `SRL::SCU::DSP::CheckEnd()` waits for the end interrupt, which only ENDI raises.

### Example

```cpp
#include <srl.hpp>
#include <srldsp/srldsp_scu.hpp>
#include "scale.udsp.h"

// The buffer must be 8-byte aligned and in high work RAM (SrlDsp::Scu::Usable checks both).
static int32_t samples[16] __attribute__((aligned(8)));

bool ScaleSamples()
{
    SrlDsp::Scu::Patch patch;

    // Word 1 of scale.udsp is "mvi ADDR,pl" (see scale.lst).
    if (!SrlDsp::Scu::AddressPatch(SRLDSP_SCALE, 1, samples, patch))
    {
        return false;
    }

    // Loads the program, applies the patch, starts at word 0 and waits until the DSP and its DMA stop.
    return SrlDsp::Scu::Run(SRLDSP_SCALE, &patch, 1);
}
```

Only a host compile against stub SRL headers has checked this example. The DSP writes work RAM by DMA, behind the SH-2 cache, so read results through the cache-through alias (address OR `0x20000000`) or purge the cache, as `CheckEnd` does.

### Driving the ports directly

`SRL::SCU::DSP` also has `WriteData`, `ReadData` and `Stop`. To move data RAM from the SH-2, stop the DSP, write the bank and word to the data RAM address port (bank in bits 7 to 6), then read or write the data port once per word (SCU User's Manual 2.3). The DSP must be stopped for program and data RAM access through the ports (SCU User's Manual 3.3). The SCU DSP is shared with other code such as LIBCPK (Cinepak), so reload your program before each use (winder `README.md`).

## Simulator and hardware status

This section restates `docs/scu-sim.md`. The simulator in `tool/scu.cpp` follows SCU User's Manual 4 and what winder and udiv need; it is not a port of MAME or Mednafen.

The model has every register in the [register table](#registers) except the V and T0 flags, all ALU operations, the [timing rules](#timing-rules-in-one-place), delay slots, LPS and BTM, and DMA that completes at once with the add codes described under [DMA, DMAH](#instruction-dma-dmah).

What it has been checked against:

| Check | Result |
| --- | --- |
| `winder.asm` and `winder2.asm` against C models, 1000 random cases each | Identical memory, flags and hit count |
| udiv for 7 dividend and divisor pairs | Quotients equal C integer division |
| `scale.udsp` | 16 words times 3 |
| winder `README.md`: winder2 sets edge flags, winder.asm only the checked flag | Same behaviour |

Not covered: DMA timing and the T0 flag, DMA into program RAM (the simulator stops), the V flag, add codes above 2 (modelled, unvalidated), and the state of ACH after a 32-bit ALU operation. Nobody has compared the model with hardware or with `DSPSIM.EXE`.

## Pitfalls and FAQ

__My program runs on after its last word.__ The checker refuses a program with no END or ENDI, and warns when the last word is not END or an unconditional jump. Program RAM keeps old words past the end of yours.

__CheckEnd never returns.__ The program ends with END. Use `SrlDsp::Scu::IsRunning`, or end with ENDI.

__A loop runs thousands of times.__ `mov n,lop` sign-extends its 8-bit immediate; use `mvi n,lop` for n above 127. MVI has the same trap at 16,777,215.

__Two loads in one word read the same bank word.__ The X bus and the Y bus each have one source field, and the assembler ORs two sources together without an error. Check the `.lst` file when you pack words.

__The line number in a checker message is above the instruction.__ Messages about a word (jump targets, delay slots, the last word) and the listing's source column use the line where the statement's first token starts, which can be the end of the line before. Assembler errors such as "conflict" point at the right line. For example, `tests/bad_scu/jump_in_slot.udsp` has the offending `jmp` on line 4 and the message says line 3.

__DMA works in the simulator but not on the Saturn.__ See [DMA use](#dma-use): the simulator has no DMA time, and the SH-2 cache can hold old data.

__Can I name a constant `X`, `S` or `C`?__ No. Every assembler keyword is reserved, including the condition codes.

__Can I write `dma d0,m0,n`?__ No. scu-dsp-asm wants `mc0`, because the DMA always advances CT0.

__Why is my jump to word 260 accepted?__ The checker reads only the low 8 bits of the target. Any target above 255 is a bug.

__Why is the BTM delay slot a `nop`?__ It doesn't have to be. Any operation word that is safe to run on every pass, including the last, can go there.

## Appendix A: opcode table

| Mnemonic | Class | Fixed bits | Fields |
| --- | --- | --- | --- |
| `nop` | Operation | `0x00000000` | none |
| `and` `or` `xor` | Operation | 29-26 = 0001, 0010, 0011 | |
| `add` `sub` `ad2` | Operation | 29-26 = 0100, 0101, 0110 | |
| `sr` `rr` `sl` `rl` | Operation | 29-26 = 1000, 1001, 1010, 1011 | |
| `rl8` | Operation | 29-26 = 1111 | |
| `mov s,x` | Operation | 25 = 1 | X source 22-20 |
| `mov mul,p` | Operation | 24-23 = 10 | |
| `mov s,p` | Operation | 24-23 = 11 | X source 22-20 |
| `mov s,y` | Operation | 19 = 1 | Y source 16-14 |
| `clr a` | Operation | 18-17 = 01 | |
| `mov alu,a` | Operation | 18-17 = 10 | |
| `mov s,a` | Operation | 18-17 = 11 | Y source 16-14 |
| `mov imm,d` | Operation | 13-12 = 01 | dest 11-8, imm8 7-0 |
| `mov s,d` | Operation | 13-12 = 11 | dest 11-8, source 3-0 |
| `mvi imm,d` | Load | 31-30 = 10, 25 = 0 | dest 29-26, imm25 24-0 |
| `mvi imm,d,cond` | Load | 31-30 = 10, 25 = 1 | dest 29-26, cond 24-19, imm19 18-0 |
| `dma` `dmah` | DMA | 31-28 = 1100 | add 17-15, hold 14, count source 13, direction 12, RAM 10-8, count 7-0 or 2-0 |
| `jmp` | Jump | 31-28 = 1101, 25 = 0 | target 7-0 |
| `jmp cond,target` | Jump | 31-28 = 1101, 25 = 1 | cond 24-19, target 7-0 |
| `btm` | Loop | 31-27 = 11100 | |
| `lps` | Loop | 31-27 = 11101 | |
| `end` | End | 31-27 = 11110 | |
| `endi` | End | 31-27 = 11111 | |

Invalid encodings: class `01`; ALU codes 0111, 1100, 1101, 1110; X-bus P code 01; D1 code 10; D1 destination 1000 and 1001; D1 source 1000 and 1011 to 1111; MVI destinations 1000, 1001, 1011, 1101 to 1111; DMA RAM codes 101 to 111, and 100 in the RAM-to-D0 direction; condition codes not in the condition table.

Reserved words in scu-dsp-asm (`keyword.enum_inc`): `a ad2 add alh all alu and btm c clr ct0 ct1 ct2 ct3 d0 dma dma0 dma1 dma2 dma4 dma8 dma16 dma32 dma64 dmah dmah0 dmah1 dmah2 dmah4 dmah8 dmah16 dmah32 dmah64 end endi equ jmp lop lps m0 m1 m2 m3 mc0 mc1 mc2 mc3 mov mul mvi nc nop ns nt0 nz nzs or org p pc pl prg ra0 rl rl8 rr rx s sl sr sub t0 top wa0 x xor y z zs`.

## Appendix B: bit-field table

| Field | Bits | Values |
| --- | --- | --- |
| X source, Y source | 22-20, 16-14 | bit 2 = increment CT; bits 1-0 = bank. `000`-`011` m0-m3, `100`-`111` mc0-mc3 |
| D1 destination | 11-8 | `0000`-`0011` mc0-mc3, `0100` rx, `0101` pl, `0110` ra0, `0111` wa0, `1010` lop, `1011` top, `1100`-`1111` ct0-ct3 |
| D1 source | 3-0 | `0000`-`0011` m0-m3, `0100`-`0111` mc0-mc3, `1001` all, `1010` alh |
| D1 immediate | 7-0 | signed 8 bits |
| MVI destination | 29-26 | `0000`-`0011` mc0-mc3, `0100` rx, `0101` pl, `0110` ra0, `0111` wa0, `1010` lop, `1100` pc |
| MVI immediate | 24-0 or 18-0 | signed 25 bits, or signed 19 bits when conditional |
| Condition | 24-19 | bit 24 sense; bit 23 0; bits 22-19 T0, C, S, Z |
| DMA add | 17-15 | `000` 0, `001` 1, `010` 2, `011` 4, `100` 8, `101` 16, `110` 32, `111` 64 |
| DMA hold | 14 | 1 = keep RA0 or WA0 |
| DMA count source | 13 | 0 = immediate in 7-0, 1 = RAM operand in 2-0 |
| DMA direction | 12 | 0 = D0 to RAM, 1 = RAM to D0 |
| DMA RAM | 10-8 | `000`-`011` banks 0-3, `100` program RAM |
| DMA count RAM | 2-0 | as X source: bit 2 = increment, bits 1-0 = bank |
| Jump target | 7-0 | word address |

## Appendix C: checker errors and warnings

From `tool/udsp.cpp` (front end):

| Kind | Message |
| --- | --- |
| Error | `expected: const NAME = value;` |
| Error | `missing ; after const NAME` |
| Error | `const NAME: expression ends too early`, `missing )`, `bad number`, `unknown name 'N'`, `unexpected 'c'`, `division by zero` |
| Error | `const NAME is defined twice` |
| Error | `expected { after asm` |
| Error | `asm { is never closed` |
| Error | `unknown statement 'kw' (expected const or asm)`, or `unexpected 'c'` |
| Error | `the file has no asm block` |
| Error | `the assembler failed` |

From scu-dsp-asm, passed through with their line and column. Messages seen while checking the examples in this manual: `expected d1 destination operand`, `expected mvi destination`, `expected dma destination operand`, `expected dma source operand`, `immediate value is out of range` (with the expected range), `conflict`, `undefined identifier`, `expected statement` (with the hint `it is not legal to assign a value to a keyword`), `expected eol or eof after instruction`.

From `tool/scu.cpp` (checker):

| Kind | Message |
| --- | --- |
| Error | `the program is empty` |
| Error | `the program has N words; program RAM holds 256` |
| Error | `word N is not a valid SCU DSP instruction (0x...)` |
| Error | `jump to word T, the program has N words` |
| Error | `mvi to PC with target T, the program has N words` |
| Error | `a jump needs a delay slot: the word after it executes before the jump takes effect` |
| Error | `a jump, branch or loop in the delay slot of the jump at word N has undefined behaviour` |
| Error | `LPS needs the word it repeats after it` |
| Error | `no END or ENDI: the program never stops` |
| Warning | `BTM is the last word: the word after it (old program RAM) would run as its delay slot` |
| Warning | `END in a delay slot: whether the jump still happens is not defined` |
| Warning | `the instruction repeated by LPS should be a plain data-move or ALU word` |
| Warning | `DMA of N words: data RAM banks hold 64, CT wraps and overwrites the start` |
| Warning | `DMA with a count of 0 moves nothing` |
| Warning | `the last word is not END or an unconditional jump: execution would run on into old program RAM` |
| Warning | `the last word is not END or an unconditional jump` (one-word programs) |

Refused examples in `tests/bad_scu/`, one per check: `bad_statement`, `const_twice`, `imm_range`, `jump_in_slot`, `jump_last`, `jump_range`, `lps_last`, `mvi_pc_range`, `no_asm`, `no_end`, `syntax`, `unclosed`, `unknown_name`. For example, this file is refused on purpose:

```
// expect: in the delay slot of the jump at word 0
asm {
    jmp 3
    jmp 3
    nop
    end
}
```

```
jump_in_slot.udsp:3:1: error: a jump, branch or loop in the delay slot of the jump at word 0 has undefined behaviour
```
