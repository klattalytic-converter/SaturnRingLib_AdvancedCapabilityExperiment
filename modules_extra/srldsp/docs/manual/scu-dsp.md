# SCU DSP programmer's manual (srldsp .udsp dialect)

How to write, check, simulate and load programs for the Saturn SCU DSP with `srldspc` and the `.udsp` dialect of the srldsp v4 language.

> __Status:__ This repo has a working host toolchain: the `.udsp` front end, the scu-dsp-asm assembler linked into `srldspc`, a checker, a listing and header generator, a disassembler and a simulator. The simulator agrees with C models of winder and winder2 and with the udiv sample. Nothing here has been compared with real hardware or with SEGA's `DSPSIM.EXE`. The Saturn-side loader `<srldsp/srldsp_scu.hpp>` has not run on a Saturn or an emulator. DMA timing, the T0 flag, the V flag, DMA address-add codes other than 0 and 2, and DMA into program RAM are not modelled or not validated. What the `all` and `alh` operands read differs between the simulator and SEGA's sample code ([8.3](#83-all-and-alh-have-two-readings)). Statements marked "unverified" come from the model or from SEGA documents and have no hardware check behind them.

> __Sources:__ Quotations and tables marked "SEGA" come from SEGA's Saturn documents: the SCU User's Manual (ST-097-R5-072694), the SCU DSP Assembler User's Manual (ST-240-A-042795) and its addendum (ST-240-A-SP1-052295), and the SCU DSP Simulator User's Manual (ST-240-B-042795) and its addendum (ST-240-B-SP1-052295). A citation such as "SCU 4.5" means the SCU User's Manual, section 4.5. [Appendix D](#appendix-d-sega-sources) lists the documents.

## Contents

1. [Overview and hardware model](#1-overview-and-hardware-model)
2. [Getting started](#2-getting-started)
3. [Language design](#3-language-design)
4. [Assembly language reference](#4-assembly-language-reference)
5. [Instruction reference](#5-instruction-reference)
6. [Quick reference](#6-quick-reference)
7. [Bus, timing and memory map](#7-bus-timing-and-memory-map)
8. [Programming guide](#8-programming-guide)
9. [Worked examples](#9-worked-examples)
10. [Saturn integration](#10-saturn-integration)
11. [Simulator and hardware status](#11-simulator-and-hardware-status)
12. [Debugging checklist](#12-debugging-checklist)
13. [Pitfalls and FAQ](#13-pitfalls-and-faq)
14. [Appendix A: opcode table](#appendix-a-opcode-table)
15. [Appendix B: bit-field table](#appendix-b-bit-field-table)
16. [Appendix C: checker errors and warnings](#appendix-c-checker-errors-and-warnings)
17. [Appendix D: SEGA sources](#appendix-d-sega-sources)

## 1. Overview and hardware model

### 1.1 The DSP inside the SCU

The SCU DSP is a small fixed-point coprocessor inside the Saturn's System Control Unit, next to the SCU's DMA controller and interrupt controller (SCU 1.1). It runs its own program from a private program RAM, works on four private data RAM banks, and reaches work RAM only through its own DMA channel on the D0 bus. The SH-2 loads a program, starts it, and waits for it to stop.

> SEGA, SCU 1.1: "DSP can handle processes that cannot be handled by the main CPU when its load has been exceeded. DSP operates at half the frequency of the main CPU. As a result, one step takes about 70 nsec."

![SCU DSP block diagram](diagrams/scu-dsp-blocks.png)
*Figure 1. SCU DSP block diagram: program RAM, four data RAM banks, the X, Y, D1 and D0 buses, the multiplier and the ALU.*

One 32-bit operation word can drive the ALU, the X bus, the Y bus and the D1 bus at once, so a single word can load two multiplier inputs, take a product, add the previous product to the accumulator and store a result (SCU 4.5). Packing these fields is where SCU DSP code gains its speed.

### 1.2 Memories

| Memory | Size | Access |
| --- | --- | --- |
| Program RAM | 256 words of 32 bits | Executed from address 0 to 255. The SH-2 writes it through the program RAM data port, or a DSP DMA writes it (SCU 2.3, 4.4). |
| Data RAM 0 to 3 | 4 banks of 64 words of 32 bits | Addressed by CT0 to CT3. The SH-2 reads and writes them through the data RAM ports while the DSP is stopped (SCU 2.3, 3.3). |
| External memory | Work RAM-H, A-bus and B-bus space | Reached only by the DMA instruction, through RA0 (reads) and WA0 (writes). Work RAM-L is out of reach ([7.2](#72-dma-rules)). |

### 1.3 Registers

| Register | Width | Purpose |
| --- | --- | --- |
| PC | 8 bits | Program counter. |
| TOP | 8 bits | Loop and return address for BTM. |
| LOP | 12 bits | Loop counter for BTM and LPS. |
| CT0 to CT3 | 6 bits each | Address inside data RAM bank 0 to 3. An `mcN` operand uses CTN and then adds 1. |
| RX, RY | 32 bits each | Multiplier inputs. RX loads from the X bus, RY from the Y bus. |
| P (PH:PL) | 48 bits | Product register: PH is the upper 16 bits, PL the lower 32. Also ALU input B. |
| A (ACH:ACL) | 48 bits | Accumulator: ACH is the upper 16 bits, ACL the lower 32. Also ALU input A. |
| ALU | 48 bits | The ALU output. `mov alu,a` copies it into A. What `all` and `alh` read is in [8.3](#83-all-and-alh-have-two-readings). |
| RA0 | 32 bits | External read address for DMA, in 4-byte units. |
| WA0 | 32 bits | External write address for DMA, in 4-byte units. |
| TN0 | | DMA transfer word counter. Programs can't read it; DSPSIM shows it as TN (SCU 4.2, ST-240-B-SP1). |
| Flags | S, Z, C, V, T0 | Sign, zero, carry, overflow, and T0 ("DMA in progress"). |

The register list follows SCU 4.1. RA0 and WA0 count 32-bit words, so an SH-2 byte address must be shifted right 2 bits before it goes into either register (SCU 4.1).

### 1.4 Arithmetic units

The multiplier takes RX times RY, 32 bits by 32 bits, and keeps the low 48 bits of the 64-bit product (SCU 4.1). The simulator treats both inputs as signed; whether the upper 16 bits match a signed multiply on hardware is unverified.

The ALU does 32-bit logic, add, subtract and shift operations on ACL and PL, and one 48-bit add, AD2, on A and P (SCU 4.1, 4.5).

### 1.5 Buses

The X bus feeds RX and P from data RAM. The Y bus feeds RY and A from data RAM. The D1 bus moves a short immediate, a data RAM word or the ALU result into a register or data RAM. The D0 bus connects the DSP's DMA channel to the rest of the Saturn. SCU 4.1 gives the X and Y buses a 14 MHz clock and the D0 bus 28 MHz.

### 1.6 Control ports on the main CPU side

The SH-2 controls the DSP through four 32-bit ports (SCU 1.3, 3.3):

| Address | Port | Use |
| --- | --- | --- |
| `0x25FE0080` | Program control port | Start, stop, single step, set PC, read flags. |
| `0x25FE0084` | Program RAM data port | Write-only. Each write stores one program word and advances the program RAM address. |
| `0x25FE0088` | Data RAM address port | Write-only. Bits 7 to 6 pick the bank, bits 5 to 0 the word. |
| `0x25FE008C` | Data RAM data port | Each access reads or writes one data RAM word and advances the address. |

Bits of the program control port, as SCU 3.3 lists them:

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

SCU 3.3 prohibits writes to the program RAM and data RAM ports while EX is 1: the SH-2 loads program RAM and moves data RAM only while the program is stopped. After END, P7 to P0 read as the address after the END word (SCU 4.3), which tells you where a program stopped.

## 2. Getting started

### 2.1 Build and run srldspc

`modules_extra/srldsp/tool/srldspc.sh` builds `srldspc` on first use with the host `g++` (C++20) and `gcc`, then runs it. The build goes to `$SRLDSPC_CACHE`, or `${TMPDIR:-/tmp}/srldspc` when that variable is unset, never into the source tree.

![srldsp toolchain](diagrams/toolchain.png)
*Figure 2. The srldsp toolchain: a `.udsp` or `.asm` source goes through the front end, scu-dsp-asm and the checker; `build` writes the `.bin`, `.lst` and `.udsp.h` files, `run` feeds the words to the simulator, and the SH-2 loads the header's image.*

```
cd modules_extra/srldsp/tool
./srldspc.sh check  prog.udsp                 # assemble and check
./srldspc.sh build  prog.udsp -o build/       # prog.bin, prog.lst, prog.udsp.h
./srldspc.sh run    prog.udsp [run options]   # simulate
./srldspc.sh disasm prog.bin [-o prog.asm]    # words back to source
./srldspc.sh report prog.udsp                 # word count by instruction kind
```

The file extension picks the SCU dialect: `.udsp` and `.asm` files go to the SCU tools, and `disasm` takes a `.bin` file of big-endian words. `srldspc` passes a plain `.asm` file to the assembler unchanged, so existing scu-dsp-asm sources such as `winder.asm` work as they are; their header is named `NAME.asm.h`.

| Option | Commands | Effect |
| --- | --- | --- |
| `-D NAME=VALUE` | all | Overrides `const NAME`. |
| `-q` | all | Hides warnings. |
| `-o DIR` or `-o FILE` | build, disasm | Output directory for `build`, output file for `disasm`. The directory must exist. |
| `--mem BASE[:BYTES]` | run | Simulated memory, one region. Default `0x06000000:0x100000`, 1 MiB of high work RAM. |
| `--load ADDR:FILE` | run | Copies a file into simulated memory before the run. Repeatable. |
| `--dump ADDR:BYTES:FILE` | run | Writes simulated memory to a file after the run. Repeatable. |
| `--ram BANK:START:COUNT` | run | Prints data RAM words after the run. Repeatable. |
| `--max N` | run | Stops after N executed words. Default 10,000,000. |

### 2.2 A first program

This program stores two constants in data RAM 0, adds them, and writes the sum to data RAM 1:

```
// Adds two constants and leaves the sum in RAM1[0].
const A_VALUE = 1200
const B_VALUE = 34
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

### 2.3 Build outputs

`build` writes three files. `first.bin` holds the words, big-endian, as the SH-2 sees them. `first.lst` lists the word index, hex word, disassembly and source line of each word. `first.udsp.h` defines `SRLDSP_FIRST_WORDS`, one `FIRST_<NAME>` per `const` as a `long long` literal (`#define FIRST_A_VALUE 1200LL`), the words in `SRLDSP_FIRST_CODE[]`, and `SRLDSP_FIRST`, a `SrlDspImage` with target `SRLDSP_TARGET_SCU` for `SrlDsp::Scu::Run`. The prefix is the file name in upper case, with characters other than letters and digits changed to `_`.

### 2.4 Load it from the Saturn side

Include `first.udsp.h` after `<srl.hpp>` and `<srldsp/srldsp_scu.hpp>`, then call `SrlDsp::Scu::Run(SRLDSP_FIRST)`. It loads the program, starts it at word 0 and waits for END. [Saturn integration](#10-saturn-integration) covers buffers and address patches.

## 3. Language design

### 3.1 One language with a dialect per chip

srldsp is one language with one dialect for each of the Saturn's DSPs. The file extension picks the dialect: `.sdsp` targets the SCSP DSP in the sound chip, and `.udsp` (or a plain `.asm` file) targets the SCU DSP. The two dialects share the front end, the `const` statement, `-D NAME=VALUE`, `//` comments, the message format `file:line:col: error: text`, the listing format and the `srldspc` commands (`docs/syntax.md` section 2, `docs/dsp-language-plan.md` section 1).

The chips differ too much to share more. The SCSP DSP runs a fixed program once per sample with no branches; the SCU DSP runs 256 words of VLIW-style code with jumps, loops, DMA and a 48-bit accumulator. The plan gives each dialect its own main unit: SCSP stream kernels that avr runs in parallel lanes, and SCU kernels over batches in work RAM that DMA moves (`dsp-language-plan.md` section 1).

Two rules from the v4 design (`docs/syntax.md` section 1) shape the SCU dialect:

- The source shows the cost. Every construct becomes a fixed set of words or disappears at compile time, and the `.lst` file shows every word.
- The escapes stay literal. `asm {}` holds scu-dsp-asm source unchanged.

### 3.2 A .udsp file today holds constants and asm blocks

In the current milestone (U1), a `.udsp` file holds `const` statements and `asm { }` blocks, nothing else:

```
udsp_file = { const_decl sep | asm_block } ;      (* at least one asm block *)
asm_block = "asm" "{" ASM_TEXT "}" ;
```

A `const` folds to an integer at compile time. It becomes an assembler assignment (`NAME = value`) on the same source line, so it is visible in every `asm` block below it, and a `#define` in the generated header. `-D` overrides it. The v4 syntax ends a `const` at the newline; a `;` after it is still legal, so older files build unchanged (`syntax.md` sections 2 and 4). Any other statement, `kernel` included, fails with "unknown statement" until U2.

### 3.3 What kernel, fn, |> and match will mean on the SCU (U2)

None of these work in `.udsp` files yet. This section describes the plan (`dsp-language-plan.md` sections 6 and 10, `syntax.md` section 1), so you can write `asm` code today that a kernel can replace later.

A `kernel` is the main unit of milestone U2. It takes batches of values in work RAM (`batch<T>`) and uniforms such as a matrix, and the compiler does the work this manual teaches by hand: it splits a batch into chunks that fit the 64-word banks, double-buffers the DMA ([9.4](#94-dma-double-buffering)), places values in data RAM banks, and packs ALU, X-bus, Y-bus and D1-bus operations into shared words. The planned types are `fixed` (the `SRL_FIXED_FORMAT` format, 16.16 by default), `int`, `vec3`, `vec4`, `mat3x4`, `mat4` and `batch<T>`. The plan's sketch, in its pre-v4 syntax:

```
kernel xform(src: batch<vec3>, dst: batch<vec3>, codes: batch<int>, uniform mv: mat3x4) {
    for each v in src {                       // the compiler picks chunk size and double-buffers the DMA
        let p = mv * v;                       // 9 MUL + adds, packed across the buses
        dst.put(p);
        codes.put(clipcode(p));               // std/3d.udsp: compares and ORs into flags
    }
}
```

`fn` declares an inline function with no recursion. On the SCU this matters more than on the SCSP: the DSP's only call mechanism (`mvi target,pc` with BTM as the return, [8.8](#88-subroutines)) uses LOP and TOP, so a call inside a BTM loop breaks the loop. An inlined `fn` costs only the words of its body.

`x |> f(a)` means `f(x, a)`. It is notation for an inline call and does not add words. On the SCSP a pipeline can end in a shift mode; the SCU has no shifter stage, and the plan doesn't define a final stage for SCU pipelines.

`match` and `if` on constants fold at compile time, so a `-D` value can pick between code paths without leaving dead words in program RAM. The U2 plan also lists a run-time `if a < b { }` that compiles to an ALU compare and a conditional jump with its delay slot filled, and `loop n { }`, which compiles to LOP with BTM, or LPS for a one-word body. Until then, write run-time branches and loops in `asm`.

The plan's `std/3d.udsp` covers matrix times vector, matrix times matrix, `dot`, `cross`, `clipcode`, `backface` (winder's test), `light` and `project`. Because the SCU DSP has no divide, `project` hands z back to the SH-2's divide unit by default, with a Newton-Raphson `recip` as the option that keeps the SH-2 free. U3 adds modulo scheduling for inner loops, with a target of a compiled `xform` within 10% of hand-written code in cycles.

### 3.4 Why asm { } stays literal

`asm {}` is the escape for everything a kernel can't say: branch-heavy code such as winder's portal clipping, hand-packed inner loops, and DMA patterns the compiler doesn't produce. The front end copies the block to scu-dsp-asm unchanged and keeps its line numbers, for four reasons:

- Existing code moves in without edits. `winder.asm` and `winder2.asm` build to the same words as `INC/winder_dsp.h`, and the tests check this.
- Every field sets bits and nothing else, so the text in the block, the `.lst` file and `disasm` output look the same.
- Errors point at your line, because the line numbers survive the copy.
- A kernel and an `asm` block can share names: U2 gives `asm` access to constants and uniforms, so you can replace hand code one piece at a time (`dsp-language-plan.md` section 6).

## 4. Assembly language reference

### 4.1 File layout

A `.udsp` file contains `const` statements and `asm { }` blocks, in any order, with `//` comments between them. Every other statement is refused with "unknown statement". A file needs at least one `asm` block. Several `asm` blocks are joined in file order into one program.

The front end rewrites each `const` line as an assignment for the assembler and copies the `asm` blocks out verbatim, keeping line numbers, so assembler errors point at the `.udsp` line.

#### DIRECTIVE: const

__Syntax:__ `const NAME = expression`

__Description:__ Defines an integer constant. The value ends at the newline, at a `//` comment or at a `;`. The expression accepts `+ - * / % << >> & | ^ ~`, unary `-` and `+`, parentheses, decimal, `0x` hex, `0b` binary, `$` hex, and the names of earlier constants and `-D` values. The constant is visible inside every `asm` block that follows it and appears in the generated header as `#define PREFIX_NAME valueLL`.

__Note:__ The name must not be an assembler keyword. `const X = 1` and `const C = 1` fail with "it is not legal to assign a value to a keyword", because `x` is a bus operand and `c` a condition code. `A`, `P`, `S` and `Z` are keywords too. The full list is in [Appendix A](#appendix-a-opcode-table).

__Note:__ Put each `const` on its own line. A `;` after the value is legal, but `const NA = 5; const NB = 6` on one line fails with "expected eol or eof after assignment" ([11.3](#113-tool-issues-found-while-checking-this-manual)).

__Note:__ Define a constant above the `asm` block that uses it. A `const` below its first use fails with "undefined identifier".

#### DIRECTIVE: asm

__Syntax:__ `asm { source }`

__Description:__ Holds scu-dsp-asm source. Inside the block, `;` starts a comment that runs to the end of the line, and braces inside comments are ignored. `//` comments are not allowed inside the block: `mvi NB,rx // c` fails with "expected eol or eof after instruction".

#### DIRECTIVE: labels

__Syntax:__ `NAME:` at the start of a line, alone or before an instruction.

__Description:__ Gives the address of the next word. Labels work as jump targets and as immediates, as in `mov LOOP,top`.

> __Note:__ In this toolchain, labels and constant names are case-sensitive: `LOOP:` does not match `jmp loop`. Keywords are not case-sensitive. SEGA's assembler treats labels as case-insensitive and allows up to 32 characters (ST-240-A section 3); the repo code is what applies here.

#### DIRECTIVE: assignment inside asm

__Syntax:__ `NAME = expression` or `NAME equ expression`

__Description:__ Defines an assembler symbol inside an `asm` block, as the udiv and winder sources do. These symbols are not exported to the header and `-D` does not override them.

> __Note:__ SEGA's assembler also has `ORG`, `ENDS`, `IF`, `IFDEF`, `ELSE`, `ENDIF`, `$` for the current address, and `\` to continue a line (ST-240-A sections 3 and 4, ST-240-A-SP1). scu-dsp-asm refuses `org` and does not support the others. Programs always start at word 0.

### 4.2 Numbers and immediates

Inside `asm`, numbers are decimal, `$` or `0x` hex, and `%` or `0b` binary. A leading `#` and a trailing `:` on an immediate are ignored, so `mvi #3:,rx` is the same as `mvi 3,rx` (scu-dsp-asm `README.rst`). SEGA's samples write `#` before immediates; you can paste them as they are.

Outside `asm`, a `const` value takes decimal, `0x`, `0b` and `$` numbers. A decimal point is refused with "unexpected '.'".

### 4.3 Expressions and precedence

The `const` front end and the assembler use different precedence:

| Level | `const` (`tool/udsp.cpp`) | Inside `asm` (scu-dsp-asm `grammar.txt`) | SEGA dspasm (ST-240-A-SP1) |
| --- | --- | --- | --- |
| 1, tightest | unary `- + ~` | `\|` and `^` | unary `+ - ~` |
| 2 | `* / %` | `&` | `* / %` |
| 3 | `+ -` | `<< >>` | `+ -` |
| 4 | `<< >>` | unary `- + ~` | `<< >>` |
| 5 | `&` | `* / %` | `&` |
| 6, loosest | `\|` and `^`, left to right | `+ -` | `\|` and `^` |

`const K = 1+2<<3` gives 24, the C and SEGA order. Inside `asm`, scu-dsp-asm reverses the bit operators: `mvi 1+2<<3,rx` gives 17 and `mvi 6&3*2,rx` gives 4, where C gives 24 and 6. Use parentheses in `asm` blocks.

In `const`, `|` and `^` share one level and run left to right, as in SEGA's table: `const NA = 0b101 | $10 ^ 1` gives 20. The v4 grammar in `syntax.md` puts `^` above `|` and adds comparisons, `!`, `if`, `match` and `/* */` comments; the `.udsp` front end doesn't accept those yet ([11.3](#113-tool-issues-found-while-checking-this-manual)).

### 4.4 The -D option

`-D NAME=VALUE` replaces the value of `const NAME` and makes `NAME` usable in later `const` expressions. It does not create an assembler symbol by itself: with no `const NAME` in the file, `mvi NAME,rx` fails with "undefined identifier". The value is read as a floating-point number and truncated to an integer, so `-D NA=3.9` gives 3.

### 4.5 Diagnostics

Messages have the form `file:line:col: error: text` or `file:line:col: warning: text`. A run with errors exits with status 1 and doesn't write any output files. [Appendix C](#appendix-c-checker-errors-and-warnings) lists every message.

## 5. Instruction reference

### 5.1 Instruction classes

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

### 5.2 Operation words

An operation word has four independent fields: ALU in bits 29 to 26, X bus in bits 25 to 20, Y bus in bits 19 to 14, and D1 bus in bits 13 to 0 (SCU 4.5). The ALU and D1 fields take one operation each. The X field takes one RX load and one P operation, and the Y field one RY load and one A operation. Write them on one line, in any order, separated by spaces; SEGA's assembler accepts up to six on a line (ST-240-A-SP1). The assembler reports "conflict" when two operations claim the same field, as in `add sub` or `mov m0,x mov m1,x`.

Each field reads the registers as they were before the word. The exceptions are `mov alu,a`, which copies the ALU result of the same word, and possibly `all` and `alh` ([8.3](#83-all-and-alh-have-two-readings)). A word with no operations is `nop`.

#### INSTRUCTION: NOP

__Syntax:__ `nop`

__Encoding:__ `0x00000000`. Inside an operation word, `nop` doesn't set any field.

__Description:__ Does nothing for one word. The assembler accepts any number of `nop` mnemonics on a line and ignores them, so `nop nop mov mul,p` is just `mov mul,p`.

__Flags:__ Unchanged.

#### INSTRUCTION: AND, OR, XOR

__Syntax:__ `and`, `or`, `xor`

__Encoding:__ ALU field (bits 29 to 26) `0001`, `0010`, `0011`.

__Operation:__ ALU = ACL AND PL, ACL OR PL, ACL XOR PL.

__Flags:__ S from bit 31 of the result, Z if the 32-bit result is 0, C cleared (SCU 4.5).

#### INSTRUCTION: ADD

__Syntax:__ `add`

__Encoding:__ ALU field `0100`.

__Operation:__ ALU = ACL + PL, 32 bits.

__Flags:__ S, Z from the 32-bit result. C is the carry out of bit 31. V is set on signed overflow and cleared otherwise.

> __Note:__ SCU 4.5 lists V for ADD, SUB and AD2. The DSPSIM addendum (ST-240-B-SP1, "Bugs") defines it: "In the actual DSP, the V flag is set when addition or subtraction results in a signed arithmetic overflow", for example two positive numbers that add up to a negative result, and "If there is no overflow, the V flag is cleared." No condition code tests V; the SH-2 reads it at bit 19 of the program control port. The srldspc simulator does not model V.

#### INSTRUCTION: SUB

__Syntax:__ `sub`

__Encoding:__ ALU field `0101`.

__Operation:__ ALU = ACL - PL, 32 bits.

__Flags:__ S, Z from the result. V on signed overflow. In the simulator, C is set when ACL is less than PL as unsigned numbers (a borrow). SCU 4.5 only says "carry"; the borrow reading is unverified. Prefer S or Z after SUB when the operands allow it, as [9.3](#93-division) does.

#### INSTRUCTION: AD2

__Syntax:__ `ad2`

__Encoding:__ ALU field `0110`.

__Operation:__ ALU = A + P, 48 bits.

__Flags:__ S, Z and C from the 48-bit result. V on signed overflow.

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

__Operation:__ PL = RAM word; PH gets the sign extension (SCU 4.5).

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

__Operation:__ ACL = RAM word; ACH gets the sign extension (SCU 4.5).

> __Note:__ `mov s,y` and `mov s,a` share one source field, with the same silent OR as the X bus.

#### INSTRUCTION: MOV imm,d

__Syntax:__ `mov imm,d` with d one of `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `top`, `ct0`-`ct3`

__Encoding:__ Bits 13 to 12 = `01`; destination in bits 11 to 8; immediate in bits 7 to 0.

__Operation:__ d = the 8-bit immediate, sign-extended (SCU 4.5 calls it signed 8-bit data). A write to `mcN` stores at CTN and then adds 1 to CTN. A write to CTN replaces any increment of CTN in the same word.

> __Note:__ The assembler accepts 0 to 255 and stores the low 8 bits, so `mov 200,lop` assembles as `mov -56,lop`, LOP becomes 0xFC8 (4040) in the simulator, and the loop runs 4041 times. Values from 128 to 255 are negative to the DSP. Use `mvi` for counts above 127. A negative immediate below -128 wraps without an error: `mov -200,rx` assembles as `mov 56,rx`.

#### INSTRUCTION: MOV s,d

__Syntax:__ `mov s,d` with s one of `m0`-`m3`, `mc0`-`mc3`, `all`, `alh`, and d as for `mov imm,d`

__Encoding:__ Bits 13 to 12 = `11`; destination in bits 11 to 8; source in bits 3 to 0 ([Appendix B](#appendix-b-bit-field-table)).

__Operation:__ d = source. In the simulator, `all` is ACL and `alh` is ACH sign-extended to 32 bits, both read from A as it was before the word. SEGA's sample code reads them as the ALU output, with `alh` as bits 47 to 16. [8.3](#83-all-and-alh-have-two-readings) explains both readings and how to write code that works under either.

__Example:__ `mov mc0,mc1` copies one word from bank 0 to bank 1 and advances both counters.

### 5.3 Load immediate

#### INSTRUCTION: MVI

__Syntax:__ `mvi imm,d` with d one of `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `pc`

__Encoding:__ Bits 31 to 30 = `10`; destination in bits 29 to 26 ([Appendix B](#appendix-b-bit-field-table)); bit 25 = 0; immediate in bits 24 to 0.

__Description:__ Loads a 25-bit immediate, sign-extended to 32 bits (SCU 4.5). `mvi imm,pc` is a jump: the next word runs as a delay slot, and TOP is set to the address of that delay slot, which is what makes subroutine calls work (SCU 4.4, 4.5).

__Flags:__ Unchanged.

> __Note:__ The assembler accepts 0 to 33,554,431 and negative values. The DSP sees bit 24 as the sign, so positive values above 16,777,215 turn negative: `mvi 33554431,pl` loads -1. MVI cannot load `ct0`-`ct3` or `top` ("expected mvi destination"); use `mov`.

#### INSTRUCTION: MVI (conditional)

__Syntax:__ `mvi imm,d,cond`

__Encoding:__ Bit 25 = 1; condition in bits 24 to 19; immediate in bits 18 to 0, sign-extended.

__Description:__ Loads the immediate only if the condition holds. With `pc` as the destination it is a conditional call or jump. SEGA's entries for every conditional MVI repeat the warning that "the address next after this command will be executed twice once before the subroutine and once after" (SCU 4.5).

__Example:__ `mvi 0,mc0,s` stores 0 only when the last ALU result was negative. See [8.7](#87-branches-and-conditional-loads).

### 5.4 Condition codes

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

> __Note:__ SCU 4.2 describes JMP NZS as taken when either flag is 0, and MVI NZS as taken when both are 0. The simulator uses "both are 0" for both, which matches the encoding.

### 5.5 DMA

#### INSTRUCTION: DMA, DMAH

__Syntax:__

```
dma[add]  d0,ram,count       ; external memory to data or program RAM
dma[add]  ram,d0,count       ; data RAM to external memory
dmah[add] d0,ram,count       ; the same, with RA0 or WA0 held
dmah[add] ram,d0,count
```

`add` is one of `0 1 2 4 8 16 32 64`; `ram` is `mc0`-`mc3`, or `prg` as a destination; `count` is an immediate from 0 to 255, or a RAM operand `m0`-`m3` or `mc0`-`mc3`.

__Encoding:__ Bits 31 to 28 = `1100`; add code in bits 17 to 15; bit 14 = hold; bit 13 = count from RAM; bit 12 = direction (0: D0 to RAM, 1: RAM to D0); RAM in bits 10 to 8; count in bits 7 to 0, or a RAM operand in bits 2 to 0 (SCU 4.5, Figures 4.8 and 4.9). Field values are in [Appendix B](#appendix-b-bit-field-table).

__Description:__ Moves `count` 32-bit words between external memory at RA0 (reads) or WA0 (writes) and the data RAM bank at CTN. CTN advances once per word. Without `h`, RA0 or WA0 advances when the transfer ends; with `h`, it keeps its starting value. The DMA runs in parallel with the program and sets T0 until it ends (SCU 4.3). A count taken from data RAM uses the low 8 bits of that word in the simulator; with `mcN`, that bank's counter also advances.

__Flags:__ T0 is 1 while the transfer runs.

> __Note:__ `dma` and `dmah` without an add number assemble as `dma2` and `dmah2`. SCU 4.5 says the default is 1; scu-dsp-asm, and so this toolchain, follows `dspasm.exe` instead (`README.rst`).

> __Note:__ The data RAM operand must be written `mcN`. `dma d0,m0,4` is refused with "expected dma destination operand", though SEGA's assembler accepts it and SCU 4.5 lists M0-M3 (`README.rst`).

> __Note:__ Add codes are disputed; [7.2](#72-dma-rules) compares the sources. Use code 2 (`dma`, `dmah`) for consecutive words and `dma0` for a fixed address. Only those two are validated in the simulator.

#### INSTRUCTION: DMA to program RAM

__Syntax:__ `dma d0,prg,count`

__Description:__ Loads program words from external memory. SCU 4.4 gives the sequence `MVI Imm,[RA0]`, `DMA D0,[PRG],SImm`, then `MVI Imm,[PC]` to start the new code. The simulator stops with "DMA into program RAM is not supported by the simulator".

### 5.6 Jumps, loops and end

#### INSTRUCTION: JMP

__Syntax:__ `jmp target` or `jmp cond,target`

__Encoding:__ Bits 31 to 28 = `1101`; bit 25 = conditional; condition in bits 24 to 19; target in bits 7 to 0.

__Description:__ Jumps to `target` after one delay slot: the word after the JMP always runs, whether or not the jump is taken. SEGA, SCU 4.3: "you should be aware that commands that are pre-fetched will be executed."

__Flags:__ Unchanged.

> __Note:__ The assembler accepts targets above 255 and writes the extra bits into the reserved field, and the checker reads only bits 7 to 0. `jmp 258` passes the checker as `jmp 2`. Keep targets to labels. SEGA's assembler warns above 256 words, for the same reason (ST-240-A-SP1, "Notes").

> __Note:__ In the simulator, JMP leaves TOP unchanged. SCU 4.1 says jumps and subroutine execution store an address in TOP; for JMP this is unverified.

#### INSTRUCTION: BTM

__Syntax:__ `btm`

__Encoding:__ `0xE0000000`.

__Description:__ If LOP is not 0, decrements LOP and jumps to TOP after a delay slot. If LOP is 0, does nothing. A loop body that ends in BTM runs LOP+1 times. BTM also returns from a subroutine called with `mvi imm,pc` when LOP is 1 (SCU 4.4).

#### INSTRUCTION: LPS

__Syntax:__ `lps`

__Encoding:__ `0xE8000000`.

__Description:__ Repeats the next word LOP+1 times, decrementing LOP to 0. SEGA, SCU 4.4: "The repeat number executes one time more than the set value." The repeated word should be an operation word; the checker warns when it is a jump, BTM, LPS, END, ENDI or DMA. The simulator counts the LPS word once per repeat in its instruction count.

#### INSTRUCTION: END

__Syntax:__ `end`

__Encoding:__ `0xF0000000`.

__Description:__ Stops the program and clears EX. A running DMA continues. SEGA, SCU 4.3: "data transfer by the DMA command continues ignoring this END command until the transfer is completed."

#### INSTRUCTION: ENDI

__Syntax:__ `endi`

__Encoding:__ `0xF8000000`.

__Description:__ Like END, and also sets the E flag, which raises the DSP end interrupt (SCU 2.2, 3.3): bit 5 of the SCU interrupt status register, vector 0x45, level A. `SRL::SCU::DSP::CheckEnd()` waits for that interrupt, so it only works with ENDI.

## 6. Quick reference

### 6.1 Instructions and operand forms

| Class | Syntax | Field | Effect | Flags |
| --- | --- | --- | --- | --- |
| Operation | `nop` | any | Nothing | none |
| Operation | `and` `or` `xor` | ALU | ALU = ACL op PL | S Z, C = 0 |
| Operation | `add` | ALU | ALU = ACL + PL | S Z C V |
| Operation | `sub` | ALU | ALU = ACL - PL | S Z C V |
| Operation | `ad2` | ALU | ALU = A + P, 48 bits | S Z C V |
| Operation | `sr` `rr` | ALU | ACL shift or rotate right 1; C = bit 0 | S Z C |
| Operation | `sl` `rl` | ALU | ACL shift or rotate left 1; C = bit 31 | S Z C |
| Operation | `rl8` | ALU | ACL rotate left 8; C = bit 24 | S Z C |
| Operation | `mov s,x` | X | RX = RAM | none |
| Operation | `mov mul,p` | X | P = RX * RY (previous word's RX, RY) | none |
| Operation | `mov s,p` | X | PL = RAM, PH = sign | none |
| Operation | `mov s,y` | Y | RY = RAM | none |
| Operation | `clr a` | Y | A = 0 | none |
| Operation | `mov alu,a` | Y | A = ALU of this word | none |
| Operation | `mov s,a` | Y | ACL = RAM, ACH = sign | none |
| Operation | `mov imm8,d` | D1 | d = imm8, sign-extended | none |
| Operation | `mov s1,d` | D1 | d = s1 | none |
| Load | `mvi imm25,dm` | whole word | dm = imm25, sign-extended; `pc` jumps with a delay slot, TOP = slot | none |
| Load | `mvi imm19,dm,cond` | whole word | The same, only if cond holds | none |
| DMA | `dma[h][add] d0,dr,n` | whole word | n words from RA0 to bank or `prg` | T0 |
| DMA | `dma[h][add] ms,d0,n` | whole word | n words from bank to WA0 | T0 |
| Jump | `jmp target` | whole word | PC = target after the delay slot | none |
| Jump | `jmp cond,target` | whole word | The same, only if cond holds | none |
| Loop | `btm` | whole word | If LOP != 0: LOP -= 1, jump to TOP after the delay slot | none |
| Loop | `lps` | whole word | Run the next word LOP+1 times | none |
| End | `end` | whole word | Stop; EX = 0 | none |
| End | `endi` | whole word | Stop; EX = 0, E = 1, DSP end interrupt | E |

### 6.2 Operand sets

| Name | Members |
| --- | --- |
| s (X and Y sources) | `m0` `m1` `m2` `m3` (no increment), `mc0` `mc1` `mc2` `mc3` (CT + 1) |
| s1 (D1 sources) | s, plus `all` and `alh` |
| d (D1 destinations) | `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `top`, `ct0`-`ct3` |
| dm (MVI destinations) | `mc0`-`mc3`, `rx`, `pl`, `ra0`, `wa0`, `lop`, `pc` |
| dr (DMA to RAM) | `mc0`-`mc3`, `prg` |
| ms (DMA from RAM) | `mc0`-`mc3` |
| n (DMA count) | 0 to 255, or s |
| add | `0` `1` `2` `4` `8` `16` `32` `64`; none means 2 |
| cond | `z` `nz` `s` `ns` `c` `nc` `t0` `nt0` `zs` `nzs` |
| imm8, imm25, imm19 | Signed 8, 25 and 19 bits |

### 6.3 Packing one operation word

One operation word takes at most one operation from each column, plus `nop` anywhere:

| ALU | X bus | Y bus | D1 bus |
| --- | --- | --- | --- |
| `and` `or` `xor` `add` `sub` `ad2` `sr` `rr` `sl` `rl` `rl8` | One of `mov s,x`; one of `mov mul,p` or `mov s,p` | One of `mov s,y`; one of `clr a`, `mov alu,a`, `mov s,a` | One of `mov imm8,d` or `mov s1,d` |

`mov s,x` and `mov s,p` share one source field, and so do `mov s,y` and `mov s,a`: give both the same source. A full word holds six operations, as in SEGA's matrix sample ([9.1](#91-matrix-vector-multiply)): `ad2 mov mc1,x mov mul,p mov mc0,y clr a mov all,mc2`.

## 7. Bus, timing and memory map

### 7.1 One word per step, about 70 ns

The DSP runs at half the SH-2 clock, one word per step, about 70 ns per step (SCU 1.1). The X and Y buses run at 14 MHz and the D0 bus at 28 MHz (SCU 4.1). At 70 ns a step, a 60 Hz frame of 16.7 ms holds about 238,000 steps, and the 256-word program RAM can run start to end about 930 times in that frame.

Use the `run` count to budget: the vertex transform in [9.2](#92-vertex-transform-loop) takes 439 steps for 16 vertices (26 per vertex), about 31 µs at 70 ns a step, plus DMA time. The simulator doesn't count DMA time or any wait for the bus, so treat its counts as lower bounds.

### 7.2 DMA rules

The DSP's DMA channel is one of the SCU's four DMA channels, beside the three SCU DMA levels 0 to 2 that the SH-2 starts (SCU 1.1). The SCU 2.1 diagrams give the DSP's DMA three areas: the A bus (cartridge and CD), the B bus (VDP1, VDP2 and SCSP) and work RAM-H. Work RAM-L at `0x00200000` is not in the DSP's DMA area; keep DSP buffers in work RAM-H, `0x06000000` to `0x060FFFFF`.

- One transfer at a time. A program has one T0 flag and one TN0 counter, so wait for T0 to clear before you start the next DMA. SEGA's samples wait with `jmp t0,label` right after the DMA word (ST-240-A-SP1, sample 3).
- END does not stop a DMA (SCU 4.3). `SrlDsp::Scu::IsRunning` checks both EX and T0.
- Counts are in 32-bit words, up to 255, and CT wraps at 64. The checker warns when an immediate count is above 64.
- Both directions advance CTN by 1 per word (SCU 4.3, Tables 4.6 and 4.7).
- Whether a program can read a bank while a DMA writes it, and how a DSP DMA shares the bus with SCU DMA levels and SH-2 accesses, is not documented in the SEGA manuals checked here. The plan's checker rule is "no read of a bank while DMA uses it" (`dsp-language-plan.md` section 3).

The address-add code (bits 17 to 15) has four conflicting descriptions. The table gives the bytes added to the external address after each 32-bit word:

| Code | Mnemonic | `srldspc run`, both directions | scu-dsp-asm `README.rst`, D0 to RAM | `README.rst`, RAM to D0 | SEGA write add value for SCU DMA levels (SCU 3.2, Table 3.3) |
| --- | --- | --- | --- | --- | --- |
| 0 | `dma0` | 0 | 0 | 0 | 0 |
| 1 | `dma1` | 4 (note printed) | 0 | 2 | 2 |
| 2 | `dma2`, `dma` | 4 | 4 | 4 | 4 |
| 3 | `dma4` | 8 (note printed) | 4 | 8 | 8 |
| 4 | `dma8` | 16 (note printed) | 0 | 16 | 16 |
| 5 | `dma16` | 32 (note printed) | 0 | 32 | 32 |
| 6 | `dma32` | 64 (note printed) | 4 | 64 | 64 |
| 7 | `dma64` | 128 (note printed) | 4 | 128 | 128 |

SCU 4.5 adds, for DSP DMA from data RAM to D0: "Only add numbers 0 and 1 are valid for the A-Bus and the write unit is 32bit. All add numbers (0 - 64) are valid for the B-Bus. Write unit is16bit; 32bit data is divided in half and written at intervals of16X (0-64)." `README.rst` calls this text incorrect and says that a `dma1` write to a 4-byte bus writes two source words to each destination word, so every other source word is lost. Only codes 0 and 2 have a check behind them in this repo.

### 7.3 SCU registers the DSP uses

All addresses are in the SCU register area, which the SH-2 reaches through the cache-through region (SCU 1.3):

| Address | Register | Bits the DSP code cares about |
| --- | --- | --- |
| `0x25FE007C` | DMA status (DSTA), read | Bit 0 DDMV: DSP DMA running. Bit 1 DDWT: DSP DMA waiting. Bit 22 DACSD: DMA is using the DSP bus (SCU 3.2). |
| `0x25FE0080` | DSP program control port (PPAF) | [1.6](#16-control-ports-on-the-main-cpu-side) |
| `0x25FE0084` | DSP program RAM data port (PPD), write | One program word per write. |
| `0x25FE0088` | DSP data RAM address port (PDA), write | Bank in bits 7 to 6, word in bits 5 to 0. |
| `0x25FE008C` | DSP data RAM data port (PDD) | One data word per access. |
| `0x25FE00A0` | Interrupt mask (IMS), write | Bit 5: mask the DSP end interrupt. SGL calls it `INT_MSK_DSP`. |
| `0x25FE00A4` | Interrupt status (IST) | Bit 5: DSP end. SGL calls it `INT_ST_DSP`; `CheckEnd` clears it by writing the complement. |

The DSP end interrupt is vector 0x45 at level A (SCU 2.2, Table 2.1; SGL `INT_SCU_DSP`). `SRL::SCU::DSP::LoadProgram` masks it and `CheckEnd` polls the status bit instead of taking the interrupt.

### 7.4 Work RAM and the SH-2 cache

Every SCU-side address has a cache-through alias with `0x20000000` added: work RAM-H is `0x06000000` cached and `0x26000000` cache-through (SCU 1.2, Figures 1.3 and 1.5). The DSP writes work RAM by DMA, which the SH-2 cache can't see.

> SEGA, SCU 1.2: "If a hit is made to the cache during access to an area that is rewritable by non-CPU devices such as the work RAM of an I/O port, an external device, or a SCU register, a value different from the actual value could be returned. When this happens, the cache-through area must be accessed."

So, for each DSP output buffer, do one of these:

- Read it through the cache-through alias (address OR `0x20000000`).
- Purge the SH-2 cache before reading it through the cached address. SGL has `slCashPurge()`; `SRL::SCU::DSP::CheckEnd` sets the purge bit (bit 4) of the SH-2 cache control register at `0xFFFFFE92`.

DMA addresses use the plain address: `SrlDsp::Scu::AddressPatch` drops the alias bits, and `Usable` accepts either form.

## 8. Programming guide

### 8.1 Timing rules in one place

These rules come from the simulator (`docs/scu-sim.md`) and SCU 4.3 and 4.4.

1. Every operand in an operation word reads the state before the word. `mov alu,a` is the exception: it takes the ALU result of the same word. `all` and `alh` may be a second exception ([8.3](#83-all-and-alh-have-two-readings)).
2. `mov mul,p` multiplies RX and RY as they stood before the word. A word that loads RX and RY and a following word that does `mov mul,p` is the shortest multiply.
3. JMP, `mvi ...,pc` and BTM run the next word before the jump takes effect. The checker refuses a jump, BTM, `mvi ...,pc` or LPS in that delay slot.
4. Several `mcN` reads of the same bank in one word add 1 to CTN once. A D1 write to CTN in the same word replaces that increment.
5. A flag keeps its value until the next word with an ALU operation.

![Jump with delay slot and BTM loop](diagrams/scu-program-flow.png)
*Figure 3. Program flow: a JMP, its delay slot running before the target, and a BTM loop that runs its delay slot on every pass and goes back to TOP while LOP is not 0.*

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

`run --ram 0:0:3` prints 1, 3, 0 after 5 executed words.

### 8.2 Data flow through P, RX, RY and A

Two paths feed the ALU. On the multiply path, the X and Y buses load RX and RY from data RAM, then `mov mul,p` puts the product in P. On the load path, `mov s,p` and `mov s,a` put a data RAM word straight into P or A. The ALU combines A and P, and `mov alu,a` writes the result back to A. Results leave through the D1 bus with `mov all,mcN`, and DMA moves data RAM to work RAM. To accumulate products, clear A, then repeat `ad2 mov alu,a` while `mov mul,p` brings in the next product.

### 8.3 ALL and ALH have two readings

The simulator and SEGA's sample code disagree on what the D1 sources `all` and `alh` read:

| Source | `srldspc run` | Other reading | Evidence for the other reading |
| --- | --- | --- | --- |
| `all` | ACL, the low 32 bits of A as it was before the word | Bits 31 to 0 of the ALU output, including the ALU operation of the same word | SEGA samples 2b and 3 (ST-240-A, ST-240-A-SP1) |
| `alh` | ACH, bits 47 to 32 of A, sign-extended | Bits 47 to 16 of the ALU output | `dsp_normal.asm`, `dsp-language-plan.md` section 3 |

SEGA's "2 x 3 + 4 x 5" sample (ST-240-A section 5 and ST-240-A-SP1, sample 2b) ends with these two words:

```
              ad2                   mov mul,p                   mov alu,a
              ad2                                                           mov all,mc2
```

The second word only stores 26 if `all` reads the sum that its own `ad2` makes; under the simulator's reading it stores 6, and `srldspc run` prints `ram2[0] = 6`. SEGA's matrix sample relies on the same reading ([9.1](#91-matrix-vector-multiply)). For `alh`, `modules_extra/scudsp/tools/sega/dsp_normal.asm` computes SGL's `slMulFX` (a 16.16 multiply) with `mov alh,...`, which needs bits 47 to 16, and `dsp-language-plan.md` section 3 says the same. No hardware check exists in this repo. Treat the SEGA reading as the likely hardware behaviour and the simulator as wrong on both points ([11.3](#113-tool-issues-found-while-checking-this-manual)).

Write code that works under both readings:

- Store with `all` only in a word that has no ALU operation, right after the `op mov alu,a` that made the value. Then the ALU output and A hold the same number. Every example in this manual follows this rule except the quoted SEGA code.
- Expect `alh` results from the simulator to be wrong for fixed-point code: it returns the integer part of a 16.16 product where hardware should return the whole 16.16 result.

### 8.4 Fixed-point conventions

Every number is an integer, and you pick the scaling. A 32 by 32 product fills 48 bits of P:

- Integer times integer: the product is in bits 31 to 0, which `all` reads.
- 16.16 times 16.16: the 16.16 result is in bits 47 to 16. On hardware, `alh` should read it in one move ([8.3](#83-all-and-alh-have-two-readings)), which is why the plan makes 16.16 the default `fixed` format. Other formats need shifts.

This program multiplies 1.5 by 2.25 in 16.16 and stores both halves:

```
// Multiplies 1.5 by 2.25 in 16.16 fixed point and stores ALL and ALH of the 48-bit product.
const X_16_16 = 0x18000             // 1.5
const Y_16_16 = 0x24000             // 2.25
asm {
        mvi X_16_16,rx
        mov 0,ct0
        mvi Y_16_16,mc0
        mov 0,ct0
        mov m0,y                    ; RY = 2.25
        mov mul,p  clr a            ; P = 1.5 * 2.25 * 2^32, 48 bits
        ad2  mov alu,a              ; A = P
        mov all,mc0                 ; RAM0[0] = bits 31-0
        mov alh,mc0                 ; RAM0[1] = ALH
        end
}
```

`run --ram 0:0:2` prints `0x60000000` (0.375 times 2^32, the fraction bits) and 3 for ALH, the integer part. Under the SEGA reading, ALH is `0x00036000`, which is 3.375 in 16.16. MVI holds 24 bits plus sign, so a 16.16 constant must stay below 256.0 to load with one `mvi`.

### 8.5 Multiply-accumulate with LPS

This dot product overlaps three stages in one repeated word: load the next pair, take the previous product, add the product before that.

```
// Dot product of four pairs: RAM0[0..3] times RAM1[0..3], sum in RAM2[0].
const N = 4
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

`run --ram 2:0:1` prints 160 (2 x 10 + 3 x 20 - 4 x 30 + 5 x 40) after 24 executed words. The loop reads pairs 2 to N-1, so LOP is N-3, N must be at least 3, and the last two products drain after the loop.

### 8.6 Loops with BTM

BTM loops over several words. Set LOP to the count minus 1 and TOP to the first word of the body, then end the body with BTM and its delay slot. The delay slot runs on every pass, including the last, so it can do the body's last store: `btm` followed by `mov all,mc2` saves a word per pass, as [9.2](#92-vertex-transform-loop) does.

LOP is shared by BTM, LPS and subroutine calls, and the DSP can't read it back. Loops don't nest through LOP: keep an outer count in data RAM and loop with a conditional jump, as [9.4](#94-dma-double-buffering) does.

### 8.7 Branches and conditional loads

Only ALU operations set flags. To test a value, bring it into the ALU first. This program clamps a negative value to zero:

```
// Clamps RAM0[0] to zero when it is negative, with a conditional MVI.
const VALUE = -5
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

`run --ram 0:0:1` prints 0; with `-D VALUE=9` it prints 9. To compare x and y, put x in ACL and y in PL, run `sub`, and branch on `z`, `s`, `zs` or `nzs`. To test a value without changing it, add 0: `mov m3,a mov 0,pl`, then `add mov alu,a` sets Z and S.

### 8.8 Subroutines

The DSP has no call instruction. A call is `mvi target,pc` with LOP set to 1, and the return is BTM (SCU 4.4, Figure 4.4). The word after the MVI runs twice: once as the delay slot before the call, and again when BTM returns to it.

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

`run --ram 0:0:1` prints 42 after 15 executed words for 14 program words, because the `nop` after the call runs twice. A BTM loop inside a subroutine overwrites the TOP and LOP that the return needs, and the DSP can't read either register back.

### 8.9 DMA use

A DMA needs three things set first: CTN for the data RAM side, RA0 or WA0 for the external side, and a count of 64 words or fewer. The checker warns when an immediate count is above 64, because CTN wraps and overwrites the start of the bank.

On hardware, the DMA runs alongside the program and T0 stays 1 until it ends (SCU 4.3). Wait with a two-word loop before you use the data or start another DMA:

```
WAIT:   jmp t0,WAIT
        nop                 ; delay slot, runs on every pass
```

The simulator finishes every DMA at once and never sets T0, so such a loop exits on the first pass, and a missing wait never shows up in `run`. An END does not stop a running DMA; `SrlDsp::Scu::IsRunning` checks both EX and T0, so the SH-2 waits for a trailing DMA too.

Addresses come from the SH-2. MVI holds 25 signed bits, so a work RAM-H word address (`0x06000000 / 4 = 0x1800000`) has bit 24 set and would load as negative. The convention in this repo is to patch the byte address divided by 8 into an MVI and shift it left once on the DSP ([9.5](#95-scaleudsp)).

### 8.10 How the DSP fits the 3D pipeline

A Saturn frame moves 3D data through these stages: the SH-2s run game logic and build matrices; vertices are transformed and lit; a divide by z projects them; the SH-2 writes VDP1 command tables; VDP1 draws. The DSP can take the transform and lighting stage, or tests such as winder's portal clipping, while the SH-2s do other work. Its strengths are multiply-accumulate on batches that fit 64-word banks; its limits are no divide, 256 words of program and 48-bit products.

A practical split, which is also the plan's default for `project`:

1. The SH-2 writes the matrix and a batch of vertices to work RAM-H and starts the DSP.
2. The DSP loads them by DMA, transforms them and writes them back ([9.2](#92-vertex-transform-loop)).
3. The SH-2 does other work, then waits for the DSP, reads the results through the cache-through alias and divides x and y by z with its own divide unit.

Check what else in the program uses the DSP. SGL's Cinepak library takes it in the `CPK_TRMODE_SCUDSPDMA` transfer mode; `sgl_cpk.h` reserves and frees it with `CPK_AllocScuDsp` and `CPK_FreeScuDsp`.

## 9. Worked examples

Each example in this chapter is a complete `.udsp` file. Each one passes `srldspc check` and was run with `srldspc run`; the run count and result follow each listing.

### 9.1 Matrix-vector multiply

This program computes out = M * (x, y, z, 1) for one vertex, with a 3 by 4 matrix in RAM0 (row-major), the vertex in RAM1 and the result in RAM2. The constant 1 comes from `mov 1,rx`, so the fourth column is the translation.

```
// out = M * (x, y, z, 1) for one vertex. M is 3x4, row-major, in RAM0; the vertex is in RAM1; out goes to RAM2.
// Each result is stored one word after the "ad2 mov alu,a" that made it, which works under both
// readings of ALL (see "ALL and ALH").
asm {
        mov 0,ct0
        mvi 1,mc0
        mvi 2,mc0
        mvi 3,mc0
        mvi 100,mc0
        mvi 4,mc0
        mvi 5,mc0
        mvi 6,mc0
        mvi 200,mc0
        mvi 7,mc0
        mvi 8,mc0
        mvi 9,mc0
        mvi 300,mc0
        mov 0,ct1
        mvi 10,mc1
        mvi 20,mc1
        mvi 30,mc1
        mov 0,ct0
        mov 0,ct1
        mov 0,ct2
; row 0
        mov mc1,x  mov mc0,y                                ; RX = x, RY = m00
        mov mc1,x  mov mul,p  mov mc0,y  clr a              ; P = x*m00; RX = y, RY = m01
        ad2  mov mc1,x  mov mul,p  mov mc0,y  mov alu,a     ; A = x*m00; P = y*m01; RX = z, RY = m02
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx      ; A += y*m01; P = z*m02; RY = m03, RX = 1
        ad2  mov mul,p  mov alu,a                           ; A += z*m02; P = 1*m03
        ad2  mov alu,a  mov 0,ct1                           ; A += m03; CT1 back to x
; row 1, whose first word also stores row 0
        mov mc1,x  mov mc0,y  mov all,mc2
        mov mc1,x  mov mul,p  mov mc0,y  clr a
        ad2  mov mc1,x  mov mul,p  mov mc0,y  mov alu,a
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx
        ad2  mov mul,p  mov alu,a
        ad2  mov alu,a  mov 0,ct1
; row 2
        mov mc1,x  mov mc0,y  mov all,mc2
        mov mc1,x  mov mul,p  mov mc0,y  clr a
        ad2  mov mc1,x  mov mul,p  mov mc0,y  mov alu,a
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx
        ad2  mov mul,p  mov alu,a
        ad2  mov alu,a
        mov all,mc2
        end
}
```

`run --ram 2:0:3` prints 240, 520 and 800 after 40 executed words. The first 20 words store the test data; the multiply itself is 19 words, 6 per row plus the last store.

SEGA's own version (ST-240-A-SP1, sample 3) does the same work in 14 words by storing each row in the word that makes it:

```
               ad2 mov mc1,x    mov   mul,p   mov   mc0,y   clr   a     mov   all,mc2
```

That word adds the translation, clears A for the next row and stores the row at once, which only works under SEGA's reading of `all` ([8.3](#83-all-and-alh-have-two-readings)). With the same matrix and vector, `srldspc run` of SEGA's sample prints 140, 320 and 500: each row without its translation. Use the longer form until a hardware test answers the question.

### 9.2 Vertex transform loop

This program transforms a batch of vertices in work RAM. The SH-2 lays out the matrix (12 words), then COUNT vertices of 3 words, and patches the address into word 1. The DSP loads both by DMA, copies each vertex to RAM3 so the three rows can reread it with a constant CT3, and writes the results after the vertices.

```
// Transforms COUNT vertices: out = M * (x, y, z, 1), integer 3x4 matrix.
// Work RAM at BASE * 8 holds the matrix (12 words, row-major), then COUNT vertices of 3 words.
// The program writes the COUNT results right after the vertices. COUNT is 21 at most (63 words in a bank).
const COUNT = 16
const BASE = 0xC00000               // byte address / 8; 0xC00000 is 0x06000000
asm {
        clr a
        mvi BASE,pl
        add  mov alu,a              ; A = BASE
        sl   mov alu,a              ; A = BASE * 2, a word address
        mov all,ra0
        mov 0,ct0
        dma d0,mc0,12               ; RAM0 = matrix; RA0 moves on by 12 words
WAIT1:  jmp t0,WAIT1
        mov 0,ct1                   ; delay slot
        dma d0,mc1,COUNT*3          ; RAM1 = vertices
WAIT2:  jmp t0,WAIT2
        mvi 12+COUNT*3,pl           ; delay slot: PL = offset of the output
        add  mov alu,a
        mov all,wa0                 ; WA0 = BASE * 2 + 12 + COUNT * 3
        mov 0,ct1
        mov 0,ct2
        mov COUNT-1,lop
        mov VERT,top
VERT:   mov 0,ct3                   ; copy x, y, z to RAM3[0..2]
        mov mc1,mc3
        mov mc1,mc3
        mov mc1,mc3
        mov 0,ct3
        mov 0,ct0
        mov mc3,x  mov mc0,y                                ; row 0
        mov mc3,x  mov mul,p  mov mc0,y  clr a
        ad2  mov mc3,x  mov mul,p  mov mc0,y  mov alu,a
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx
        ad2  mov mul,p  mov alu,a
        ad2  mov alu,a  mov 0,ct3
        mov mc3,x  mov mc0,y  mov all,mc2                   ; row 1; stores row 0
        mov mc3,x  mov mul,p  mov mc0,y  clr a
        ad2  mov mc3,x  mov mul,p  mov mc0,y  mov alu,a
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx
        ad2  mov mul,p  mov alu,a
        ad2  mov alu,a  mov 0,ct3
        mov mc3,x  mov mc0,y  mov all,mc2                   ; row 2; stores row 1
        mov mc3,x  mov mul,p  mov mc0,y  clr a
        ad2  mov mc3,x  mov mul,p  mov mc0,y  mov alu,a
        ad2  mov mul,p  mov mc0,y  mov alu,a  mov 1,rx
        ad2  mov mul,p  mov alu,a
        ad2  mov alu,a
        btm
        mov all,mc2                 ; delay slot: stores row 2
        mov 0,ct2
        dma mc2,d0,COUNT*3          ; results to work RAM
WAIT3:  jmp t0,WAIT3
        nop
        end
}
```

The test loads a matrix that rotates 90 degrees about z, scales by 2 and translates by (10, 20, 30), and 16 vertices (i, -i, 3i + 1) for i = 0 to 15:

```
$ ./srldspc.sh run xform.udsp --load 0x06000000:xin.bin --dump 0x060000F0:192:xout.bin
xform.udsp: 439 instructions, 108 DMA words, ended with END
```

`xout.bin` equals a Python reference byte for byte; the first two vertices come out as (10, 20, 32) and (12, 22, 38). The program is 49 words; the loop body is 26 words per vertex. The matrix entries are integers here. For a 16.16 matrix, store each row with `alh` in place of `all` and see [8.3](#83-all-and-alh-have-two-readings) before you trust the simulator's numbers.

### 9.3 Division

The SCU DSP has no divide instruction (SCU 4.2). This program divides by shift and subtract, one quotient bit per BTM pass. It tests R' - D with the sign flag, which SCU 4.5 defines, rather than SUB's carry, whose meaning is unverified; that limits D to 1 to 2^30 - 1.

```
// Unsigned 32-bit division by shift and subtract: RAM0[0] = N / D, RAM0[1] = N % D.
// D must be between 1 and 2^30 - 1, so R' - D below fits the sign flag.
const N_VALUE = 1000000
const D_VALUE = 7
asm {
        mov 0,ct0
        mvi N_VALUE,mc0             ; RAM0[0] = N; it becomes Q
        mov 0,mc0                   ; RAM0[1] = R = 0
        mov 0,ct1
        mvi D_VALUE,mc1             ; RAM1[0] = D
        mov 0,ct1
        mov 31,lop                  ; 32 passes
        mov LOOP,top
LOOP:   mov 0,ct0
        mov m0,a  mov 0,pl          ; A = Q, PL = 0
        sl   mov alu,a              ; A = Q << 1, C = the bit shifted out
        mvi 1,pl,c                  ; PL = that bit
        mov all,mc0                 ; RAM0[0] = Q << 1, CT0 = 1
        mov m0,a                    ; A = R
        sl   mov alu,a              ; A = R << 1
        or   mov alu,a              ; A = R' = (R << 1) | bit
        mov all,mc0  mov m1,p       ; RAM0[1] = R', P = D
        sub  mov alu,a              ; A = R' - D; S = 1 when R' < D
        jmp s,NEXT                  ; R' < D: keep R', quotient bit stays 0
        mov 1,ct0                   ; delay slot, both paths
        mov all,mc0                 ; RAM0[1] = R' - D
        mov 0,ct0
        mov m0,a  mov 1,pl
        or   mov alu,a              ; quotient bit 0 = 1
        mov all,mc0
NEXT:   btm
        nop
        end
}
```

`run --ram 0:0:2` prints 142857 and 1. The program is 28 words. The cost is 457 executed words plus 5 for each 1 bit in the quotient: 472 for 649 / 49, 492 for 1000000 / 7, and 577 for 16777215 / 1. The run takes 32 µs to 43 µs at 70 ns a step. When the SH-2 is free, its divide unit is the faster choice, which is why the plan hands z to the SH-2 by default. Runs with `-D` for 649 / 49, 100 / 10, 7 / 7, 0 / 5, 123456 / 123457 and 16000000 / 3 match C integer division. `mvi` limits N to 16,777,215 here; load a larger N by DMA.

`modules_extra/scudsp/tools/sega/udiv.asm` is SEGA's version. It doubles the divisor and a partial quotient until the divisor would pass the dividend, adds the partial quotient to the result, subtracts, and repeats on the remainder with `jmp DIVIDE`. It is entered with the call pattern in [8.8](#88-subroutines) and returns with BTM:

```
$ ./srldspc.sh run ../../scudsp/tools/sega/udiv.asm --ram 1:1:1 -q
../../scudsp/tools/sega/udiv.asm: 199 instructions, 3 DMA words, ended with END
ram1[1] = 13 (0x0000000d)
```

649 / 49 = 13. The test suite runs seven dividend and divisor pairs this way. The checker warns that udiv's last word is BTM.

### 9.4 DMA double buffering

A DMA runs beside the program, so the DSP can load the next chunk into one bank while it works on another. This program scales PAIRS * 2 chunks of 16 words: RAM0 and RAM1 take turns as the input buffer, RAM2 holds the output, and RAM3[0] counts the pairs left. The DSP has one DMA channel, so the write-back of a chunk and the load of the next one run one after the other; the overlap is between the load and the multiply loop.

```
// Multiplies PAIRS * 2 chunks of CHUNK words by SCALE, from IN to OUT in work RAM.
// While the DSP scales one chunk, its DMA loads the next one into the other bank (RAM0 and RAM1 take turns).
// IN and OUT are byte address / 8, patched by the SH-2.
const CHUNK = 16
const PAIRS = 4
const SCALE = 3
const IN = 0xC00000                 // 0x06000000
const OUT = 0xC02000                // 0x06010000
asm {
        clr a
        mvi IN,pl
        add  mov alu,a
        sl   mov alu,a
        mov all,ra0                 ; RA0 = IN as a word address; DMA moves it on
        clr a
        mvi OUT,pl
        add  mov alu,a
        sl   mov alu,a
        mov all,wa0                 ; WA0 = OUT as a word address
        mov 0,ct3
        mvi PAIRS,mc3               ; RAM3[0] = pairs left
        mvi SCALE,rx
        mov 0,ct0
        dma d0,mc0,CHUNK            ; chunk 0 into RAM0
WAIT0:  jmp t0,WAIT0
        nop
PAIR:   mov 0,ct1
        dma d0,mc1,CHUNK            ; load the odd chunk into RAM1 ...
        mov 0,ct0                   ; ... while RAM0 is scaled into RAM2
        mov 0,ct2
        mov CHUNK-1,lop
        mov LOOP0,top
LOOP0:  mov mc0,y
        mov mul,p  clr a
        ad2  mov alu,a
        btm
        mov all,mc2                 ; delay slot: store
WAIT1:  jmp t0,WAIT1                ; RAM1 loaded
        mov 0,ct2
        dma mc2,d0,CHUNK            ; write the even chunk
WAIT2:  jmp t0,WAIT2
        mov 0,ct3                   ; delay slot
        mov m3,a  mov 1,pl
        sub  mov alu,a              ; one pair less; Z on the last pair
        mov all,mc3
        jmp z,LAST                  ; last pair: nothing left to load
        mov 0,ct0                   ; delay slot
        dma d0,mc0,CHUNK            ; load the next even chunk into RAM0 ...
LAST:   mov 0,ct1                   ; ... while RAM1 is scaled into RAM2
        mov 0,ct2
        mov CHUNK-1,lop
        mov LOOP1,top
LOOP1:  mov mc1,y
        mov mul,p  clr a
        ad2  mov alu,a
        btm
        mov all,mc2
WAIT3:  jmp t0,WAIT3
        mov 0,ct2
        dma mc2,d0,CHUNK            ; write the odd chunk
WAIT4:  jmp t0,WAIT4
        mov 0,ct3
        mov m3,a  mov 0,pl
        add  mov alu,a              ; Z when no pairs are left
        jmp nz,PAIR
        nop
        end
}
```

With 128 input words at `0x06000000`:

```
$ ./srldspc.sh run dbuf.udsp --load 0x06000000:din.bin --dump 0x06010000:512:dout.bin
dbuf.udsp: 777 instructions, 256 DMA words, ended with END
```

`dout.bin` holds every input word times 3. With `-D PAIRS=1` the run moves 64 DMA words, which shows that the last pair loads nothing past the input. The program is 58 words.

The pattern has three rules. Start the next load before the multiply loop and wait for T0 after it. Keep the loop off the bank that is loading. Wait for each write-back before you refill the output bank. The simulator completes every DMA at once, so it checks the data flow but not the overlap; only hardware shows how many steps the overlap saves.

### 9.5 scale.udsp

`tests/good/scale.udsp` multiplies 16 words in work RAM by 3, in place:

```
// Multiplies 16 words in work RAM by 3, in place. The SH-2 patches ADDR (the byte address divided by 8, the same trick
// winder uses) before the program is loaded; the default is the start of high work RAM.
const COUNT = 16
const SCALE = 3
const ADDR = 0xC00000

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

The address arrives divided by 8 because MVI holds 25 signed bits: high work RAM at `0x06000000` divided by 4 is `0x1800000`, which has bit 24 set and would load as negative. Divided by 8 it is `0xC00000`, and one `sl` turns it into the word address that RA0 and WA0 need. The loop body is four words plus BTM and its delay slot, and it runs COUNT times. The `dmah2` keeps RA0 and WA0, so the output goes back over the input. The program does not wait for T0 after the first DMA; that is safe in the simulator and unverified on hardware. Add a `jmp t0` wait ([8.9](#89-dma-use)) before you run it on a Saturn.

```
$ ./srldspc.sh run ../tests/good/scale.udsp --load 0x06000000:in.bin --dump 0x06000000:64:out.bin
../tests/good/scale.udsp: 112 instructions, 32 DMA words, ended with END
```

With `in.bin` holding 1 to 16 as big-endian words, `out.bin` holds 3 to 48.

### 9.6 The winder prologue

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

## 10. Saturn integration

`<srldsp/srldsp_scu.hpp>` loads and starts images that `srldspc build` produces. Include it after `<srl.hpp>`. It wraps `SRL::SCU::DSP` from `saturnringlib/srl_scu.hpp`. It has not run on hardware or an emulator.

#### FUNCTION: SrlDsp::Scu::Run

__Syntax:__ `bool Run(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0, bool wait = true)`

__Description:__ Calls `Load`, then `Start(0)`, then, if `wait` is true, spins until `IsRunning()` returns false. Returns `false` if `Load` refused the image. `srlDspScuRun` is the same function under the plan's name.

#### FUNCTION: SrlDsp::Scu::Load

__Syntax:__ `bool Load(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0)`

__Description:__ Copies the image to program RAM from word 0 with `SRL::SCU::DSP::LoadProgram`, then writes each patch word over its slot. Returns `false` and loads nothing if the target is not `SRLDSP_TARGET_SCU`, the size is 0, not a multiple of 4 or above 1024 bytes, or a patch index is outside the program. `LoadProgram` stops the DSP and masks the DSP end interrupt first.

#### FUNCTION: SrlDsp::Scu::AddressPatch

__Syntax:__ `bool AddressPatch(const SrlDspImage& image, uint16_t word, const void* buffer, Patch& patch)`

__Description:__ Builds a patch that puts `buffer`'s address divided by 8 into the immediate of an unconditional MVI at index `word`, keeping its destination. Returns `false` if the word is not an unconditional MVI, is outside the image, or `buffer` fails `Usable()`.

__Note:__ Find the word index in the `.lst` file. In `scale.udsp` and in the examples of [9.2](#92-vertex-transform-loop) and [9.4](#94-dma-double-buffering), the first `mvi ...,pl` is word 1. In `dbuf.udsp`, `mvi OUT,pl` is word 6.

#### FUNCTION: SrlDsp::Scu::Usable

__Syntax:__ `bool Usable(const void* pointer)`

__Description:__ True if the address is 8-byte aligned and inside high work RAM, `0x06000000` to `0x060FFFFF`. Cache-through addresses (`0x2xxxxxxx`) pass; the alias bits are dropped.

#### FUNCTION: SrlDsp::Scu::Start

__Syntax:__ `void Start(uint8_t entry = 0)`

__Description:__ Starts the loaded program at `entry`. It calls `SRL::SCU::DSP::Start`, which writes EX, LE and the address to the program control port.

#### FUNCTION: SrlDsp::Scu::IsRunning

__Syntax:__ `bool IsRunning()`

__Description:__ True while bit 16 (EX) or bit 23 (T0) of the program control port is set. Use it for programs that end with END. `SRL::SCU::DSP::CheckEnd()` waits for the end interrupt, which only ENDI raises. Each call reads the port, which clears the V and E flags (SCU 3.3).

### 10.1 Example: scale.udsp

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

Only a host compile against stub SRL headers has checked this example. The DSP writes work RAM by DMA, behind the SH-2 cache, so read results through the cache-through alias (address OR `0x20000000`) or purge the cache ([7.4](#74-work-ram-and-the-sh-2-cache)).

### 10.2 SH-2 side pattern with SGL

This pattern runs the vertex transform of [9.2](#92-vertex-transform-loop) beside the SH-2: start the DSP, do other work, then collect the results before `slSynch()`. It uses `xform.udsp.h` from `srldspc build xform.udsp`.

```cpp
#include <srl.hpp>
#include <srldsp/srldsp_scu.hpp>
#include "xform.udsp.h"

// Matrix (12 words), then XFORM_COUNT vertices, then XFORM_COUNT results, 3 words each, as xform.udsp expects.
// An SGL program's static data is in high work RAM, which the DSP's DMA can reach.
static int32_t batch[12 + XFORM_COUNT * 3 * 2] __attribute__((aligned(8)));

// Copies the input and starts the DSP. The SH-2 is free until FinishTransform().
bool StartTransform(const int32_t matrix[12], const int32_t* vertices)
{
    for (int i = 0; i < 12; i++)
    {
        batch[i] = matrix[i];
    }

    for (int i = 0; i < XFORM_COUNT * 3; i++)
    {
        batch[12 + i] = vertices[i];
    }

    // Word 1 of xform.udsp is "mvi BASE,pl" (see xform.lst).
    SrlDsp::Scu::Patch patch;

    if (!SrlDsp::Scu::AddressPatch(SRLDSP_XFORM, 1, batch, patch))
    {
        return false;
    }

    return SrlDsp::Scu::Run(SRLDSP_XFORM, &patch, 1, false);
}

// Waits for the program and its last DMA, then returns the results through the cache-through alias.
const volatile int32_t* FinishTransform()
{
    while (SrlDsp::Scu::IsRunning())
    {
    }

    const uintptr_t results = reinterpret_cast<uintptr_t>(&batch[12 + XFORM_COUNT * 3]);
    return reinterpret_cast<const volatile int32_t*>(results | 0x20000000UL);
}

void Frame(const int32_t matrix[12], const int32_t* vertices)
{
    StartTransform(matrix, vertices);

    // SH-2 work that does not touch batch[] runs here, beside the DSP.

    const volatile int32_t* transformed = FinishTransform();
    (void)transformed;            // build VDP1 commands from transformed[0 .. XFORM_COUNT * 3 - 1]

    slSynch();
}
```

The SH-2 writes the input through the cached address. The results come back through the cache-through alias, so no stale line can hide them; if you read them through `batch` itself, call SGL's `slCashPurge()` first. Don't touch `batch` between `StartTransform` and `FinishTransform`. This code compiles on the host against stub SRL and SGL headers; it has not run on a Saturn.

### 10.3 Driving the ports directly

`SRL::SCU::DSP` also has `WriteData`, `ReadData` and `Stop`. To move data RAM from the SH-2, stop the DSP, write the bank and word to the data RAM address port (bank in bits 7 to 6), then read or write the data port once per word (SCU 2.3). The DSP must be stopped for program and data RAM access through the ports (SCU 3.3). SCU 2.3 gives the load order: clear bits 16 and 17 of the program control port, write the start address, then write the words.

### 10.4 Sharing the DSP

The SCU DSP is shared with other code such as SGL's Cinepak library ([8.10](#810-how-the-dsp-fits-the-3d-pipeline)), so reload your program before each use (winder `README.md`). `Run` always reloads.

## 11. Simulator and hardware status

### 11.1 What srldspc run models

This section restates `docs/scu-sim.md`. The simulator in `tool/scu.cpp` follows SCU 4 and what winder and udiv need; it is not a port of MAME or Mednafen.

The model has every register in the [register table](#13-registers) except the V and T0 flags and TN0, all ALU operations, the [timing rules](#81-timing-rules-in-one-place), delay slots, LPS and BTM, and DMA that completes at once with the add codes in [7.2](#72-dma-rules). Memory is one region (`--mem`) plus the four data RAM banks.

| Check | Result |
| --- | --- |
| `winder.asm` and `winder2.asm` against C models, 1000 random cases each | Identical memory, flags and hit count |
| udiv for 7 dividend and divisor pairs | Quotients equal C integer division |
| `scale.udsp` | 16 words times 3 |
| winder `README.md`: winder2 sets edge flags, winder.asm only the checked flag | Same behaviour |
| The examples in this manual | Results as stated with each one |

Not covered: DMA timing and the T0 flag, DMA into program RAM (the simulator stops), the V flag, add codes other than 0 and 2 (modelled, unvalidated), the state of ACH after a 32-bit ALU operation, and the `all` and `alh` readings of [8.3](#83-all-and-alh-have-two-readings). Nobody has compared the model with hardware or with `DSPSIM.EXE`.

### 11.2 SEGA's DSPSIM.EXE

SEGA's simulator, `dspsim.exe`, is in the repo at `modules_extra/scudsp/tools/sega/DSPSIM.EXE`, beside `DSPASM.EXE`. Both are MS-DOS programs; this repo doesn't run them. The facts below come from ST-240-B and its addendum ST-240-B-SP1 (version 2.11, May 1995).

- It simulates program RAM, the four data RAM banks and "a 256-megabyte external memory space" for DMA. External addresses are byte addresses and must be divisible by 4; an `L` suffix multiplies an address by 4.
- `P`, `PE` and `PR` set program memory to 256 words (default) or 2048 words. SEGA's assembler accepts up to 2048 words with a warning, so you can develop first and shrink later; jumps past word 255 don't work on hardware (ST-240-A-SP1).
- `V`, `VS` and `VM` pick the "Model S" (small box, default) or "Model M" (midbox) target; `dspasm -m` matches. The documents don't say how the models differ.
- Addresses and values are hex; repeat counts are decimal. A batch file of commands runs with `dspsim batchfile`.
- Version 2.11 has a V flag bug: SEGA, ST-240-B-SP1, "Bugs": "In the simulator, the V flag is set whenever the C flag is set as a result of addition or subtraction, and it is never cleared. To clear it, you must issue the command r v 0."

| Command | Use |
| --- | --- |
| `A [addr]` | Mini-assembler; no labels, directives or expressions |
| `B addr`, `B`, `B-`, `BX [n]` | Set, list, clear all, clear one breakpoint |
| `D [ram] [a1 [a2]]` | Dump memory: `p` program, `m` external, `r0`-`r3` data RAM |
| `E [ram] addr [value]` | Enter values |
| `F [ram] a1 a2 value` | Fill |
| `G [a1 [a2]]` | Run from a1, stop at a2 |
| `H [n]`, `H+`, `H-`, `H@` | Register history (up to 512 steps) |
| `L ram file addr`, `W ram a1 a2 file` | Load and write binary or S-record files |
| `M ram1 a1 a2 [ram2] a3` | Move memory |
| `R`, `R@`, `R reg value` | Show, clear, set registers and flags (PC, TP, LP, CT0-CT3, TN, RA, WA, RX, RY, PH, PL, ACH, ACL) |
| `S [n]` | Step n words |
| `U [a1 [a2]]` | Disassemble, one column per bus |

`U` lines operation words up in columns by bus. SEGA suggests it as an optimization aid (ST-240-B section 6); `srldspc` lists one word per line in the `.lst` file instead.

### 11.3 Tool issues found while checking this manual

> __Note:__ These differences between `srldspc` and its specification or SEGA's documents showed up while every example here was rechecked. The manual describes the tool as it is; none of them is fixed in this change.
>
> 1. Simulator: `all` and `alh` read A as it was before the word, and `alh` returns bits 47 to 32. SEGA's samples need the ALU output of the same word, and `dsp_normal.asm` and the plan need bits 47 to 16 ([8.3](#83-all-and-alh-have-two-readings)).
> 2. Front end: two `const` statements on one line, separated by `;`, fail with "expected eol or eof after assignment", although `syntax.md` lets `;` separate statements. Both assignments land on one assembler line.
> 3. Front end: `const` expressions give `|` and `^` one precedence level; `syntax.md` puts `^` above `|`. Comparisons, `!`, `if`, `match` and `/* */` comments from the v4 shared core are not accepted in `.udsp` files.
> 4. Front end: a newline after a binary operator ends the `const` (`const NA = 1 +` then `2` on the next line fails with "expression ends too early"); `syntax.md` treats that newline as white space.
> 5. Front end: the message "expected: const NAME = value;" still shows the `;`.
> 6. Listing and checker: the source line of a word can be one or more lines early. In `scale.lst`, word 0 (`clr a`, line 8) shows line 5, the last `const`. Assembler errors such as "conflict" point at the right line.
> 7. Assembler messages: each one is followed by a second line at `1:1` that repeats it with a doubled prefix, such as `error: error: conflict`.

## 12. Debugging checklist

Work down the list when a program gives wrong results or doesn't stop.

1. Run `srldspc check` with warnings on. Read every warning about LPS bodies, DMA counts and the last word.
2. Open the `.lst` file. Check that each word holds the operations you meant: look for ORed sources (`mov mc0,x mov mc1,p` becomes `mov mc1,x mov mc1,p`) and for `mov n,lop` with n above 127.
3. Check every delay slot: the word after each `jmp`, `btm` and `mvi ...,pc` runs on both paths.
4. Check CT values at every `mcN` access, and remember that CT wraps at 64.
5. Check that each flag test follows the ALU operation that sets it, with no ALU word between them.
6. Check that every `mov all,...` follows an `op mov alu,a` in a word with no ALU operation ([8.3](#83-all-and-alh-have-two-readings)).
7. Run it in the simulator with `--ram` dumps of each bank and `--dump` of the work RAM it writes. Compare with a C or Python model of the same arithmetic.
8. Check the address patch: the patched word is an MVI, the buffer is 8-byte aligned in work RAM-H, and the DSP shifts the value left once.
9. Check every DMA wait: a `jmp t0` loop after each DMA whose data the program uses, and before each new DMA. The simulator can't find a missing one.
10. On the SH-2 side, read DSP results through the cache-through alias or purge the cache, and wait with `IsRunning` (END) or `CheckEnd` (ENDI), not the other.
11. On hardware, read the program control port after a hang: EX shows whether the program still runs, T0 whether a DMA is stuck, and P7 to P0 where it stopped. DMA status bit 0 (`0x25FE007C`) shows a running DSP DMA.
12. Reload the program before each use if anything else, such as Cinepak, uses the DSP.

## 13. Pitfalls and FAQ

__My program runs on after its last word.__ The checker refuses a program with no END or ENDI, and warns when the last word is not END or an unconditional jump. Program RAM keeps old words past the end of yours.

__CheckEnd never returns.__ The program ends with END. Use `SrlDsp::Scu::IsRunning`, or end with ENDI.

__A loop runs thousands of times.__ `mov n,lop` sign-extends its 8-bit immediate; use `mvi n,lop` for n above 127. MVI has the same trap at 16,777,215.

__A nested loop stops early or never ends.__ BTM, LPS and subroutine calls share LOP. Keep outer counts in data RAM ([8.6](#86-loops-with-btm)).

__Two loads in one word read the same bank word.__ The X bus and the Y bus each have one source field, and the assembler ORs two sources together without an error. Check the `.lst` file when you pack words.

__The line number in a checker message is above the instruction.__ See [11.3](#113-tool-issues-found-while-checking-this-manual), item 6. For example, `tests/bad_scu/jump_in_slot.udsp` has the offending `jmp` on line 4 and the message says line 3.

__DMA works in the simulator but not on the Saturn.__ See [8.9](#89-dma-use): the simulator has no DMA time, and the SH-2 cache can hold old data.

__A SEGA sample gives different numbers in srldspc.__ Look for `mov all` or `mov alh` in a word with an ALU operation ([8.3](#83-all-and-alh-have-two-readings)).

__Can I name a constant `X`, `S` or `C`?__ No. Every assembler keyword is reserved, including the condition codes.

__Can I write `dma d0,m0,n`?__ No. scu-dsp-asm wants `mc0`, because the DMA always advances CT0.

__Why is my jump to word 260 accepted?__ The checker reads only the low 8 bits of the target. Any target above 255 is a bug.

__Why is the BTM delay slot a `nop`?__ It doesn't have to be. Any operation word that is safe to run on every pass, including the last, can go there.

__Can a DMA reach work RAM-L?__ No. The DSP's DMA reaches work RAM-H, the A bus and the B bus (SCU 2.1).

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

Invalid encodings: class `01`; ALU codes 0111, 1100, 1101, 1110; X-bus P code 01; D1 code 10; D1 destination 1000 and 1001; D1 source 1000 and 1011 to 1111; MVI destinations 1000, 1001, 1011, 1101 to 1111; DMA RAM codes 101 to 111, and 100 in the RAM-to-D0 direction; condition codes not in the condition table. scu-dsp-asm notes that `dspasm.exe` sometimes emits the undefined X-bus code 001 for words with no X-bus operation (`README.rst`); the checker refuses such words.

Reserved words in scu-dsp-asm (`keyword.enum_inc`): `a ad2 add alh all alu and btm c clr ct0 ct1 ct2 ct3 d0 dma dma0 dma1 dma2 dma4 dma8 dma16 dma32 dma64 dmah dmah0 dmah1 dmah2 dmah4 dmah8 dmah16 dmah32 dmah64 end endi equ jmp lop lps m0 m1 m2 m3 mc0 mc1 mc2 mc3 mov mul mvi nc nop ns nt0 nz nzs or org p pc pl prg ra0 rl rl8 rr rx s sl sr sub t0 top wa0 x xor y z zs`. SEGA's assembler reserves `ALH ALL ALU M0 M1 M2 M3 MC0 MC1 MC2 MC3 MUL` and warns that using them as labels "may cause your code to be assembled in ways you probably didn't expect" (ST-240-A-SP1).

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
| Error | `const NAME: expression ends too early`, `missing )`, `bad number`, `unknown name 'N'`, `unexpected 'c'`, `division by zero` |
| Error | `const NAME is defined twice` |
| Error | `expected { after asm` |
| Error | `asm { is never closed` |
| Error | `unknown statement 'kw' (expected const or asm)`, or `unexpected 'c'` |
| Error | `the file has no asm block` |
| Error | `the assembler failed` |

From scu-dsp-asm, passed through with their line and column, each followed by a repeat at `1:1`. Messages seen while checking the examples in this manual: `expected d1 destination operand`, `expected mvi destination`, `expected dma destination operand`, `expected dma source operand`, `immediate value is out of range` (with the expected range), `conflict`, `undefined identifier`, `expected statement` (with the hint `it is not legal to assign a value to a keyword`), `expected eol or eof after instruction`, `expected eol or eof after assignment`.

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

From `tool/scu.cpp` (simulator), printed by `run`: `DMA into program RAM is not supported by the simulator`, `DMA read outside the mapped memory (0x...)`, `DMA write outside the mapped memory (0x...)`, `did not reach END within N instructions`, and the note `DMA add code N: the model treats it as ...`.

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

## Appendix D: SEGA sources

The repository owner confirmed that these documents are no longer confidential. This manual quotes short passages and adapts tables from them, marked "SEGA" with section numbers. The extracted text was checked; figures that did not survive text extraction are not used.

| Document | Title | Used for |
| --- | --- | --- |
| ST-097-R5-072694 | SCU User's Manual | Hardware model, ports, registers, instruction set, DMA, interrupts, memory map, cache |
| ST-240-A-042795 | SCU DSP Assembler User's Manual | Source format, directives, operator precedence, sample programs |
| ST-240-A-SP1-052295 | SCU DSP Assembler User's Manual Addendum (5/1/95) | Reserved words, 2048-word programs, samples 2b and 3 |
| ST-240-B-042795 | SCU DSP Simulator User's Manual | DSPSIM commands and tips |
| ST-240-B-SP1-052295 | SCU DSP Simulator User's Manual Addendum (5/17/95) | DSPSIM 2.11 commands, memory model, V flag definition and bug |
| ST-124-R1-091394, ST-129-R2-SP1-061995, ST-151-R4-020197 | Saturn/32X Graphics References, Virtual CD System Supplementary Manual, software development standards | Searched; they have no SCU DSP, SCU DMA or cache material |
