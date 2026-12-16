# srldsp surface syntax (v4 design)

This document defines the next surface syntax for both dialects. It changes the front end only: the lexer, the `.sdsp` parsers in `tool/scsp.cpp` and `tool/kernel_scsp.cpp`, and the constant scanner in `tool/udsp.cpp`. The parsers still fill `scsp::Program`, `scsp::Kernel` and `udsp::Program`; the lane scheduler, the encoder, the checker and the hardware rules in [dsp-language-plan.md](dsp-language-plan.md) section 3 do not change. The commands (`check`, `build`, `disasm`, `run`, `report`) and their options do not change.

## 1. Design principles

The source shows the cost. From Rust: no hidden cost. Every construct either becomes a fixed set of steps (a term is one MAC step, an output is one store) or disappears at compile time (`const`, `let`, `fn`, `for`, `match`, `|>`). Nothing allocates behind your back, and `report` and the `.lst` file still show every step, COEF, MADRS, SCU word and cycle. Rust's traits are rejected, even a lite version: the SCSP dialect has two element types and one coefficient type, so neither traits nor generics would have anything to dispatch on.

A type says where the data lives. From Rust: explicit types on every parameter. `i16` is a stream element in sound RAM, `coef` is a COEF slot set per lane, and `shared coef` is one COEF slot for all lanes. Because the type already says this, the `in`, `out` and `uniform` keywords go: inputs are parameters, outputs follow `->`. From F#: `let` infers its type from the right side, since a local value is always a number or a sum of terms. Rust's `[T; N]` array syntax is rejected because `[[coef; 4]; 3]` reads inside out; `coef[3][4]` stays.

Every name is bound once. From F#: immutable `let`, and from the current checker: each output element is assigned exactly once. There is no `mut` and no reassignment, so a reader can find the one line that defines any value.

Data flows left to right. From F#: `x |> f(a)` means `f(x, a)`, and a pipeline can end in a shift mode (`|> x2clamp`) that sets how the result is stored. The pipe is sugar for an inline call and costs nothing. F#'s `>>` composition, currying and partial application are rejected: they need function values, and srldsp has none at run time.

Choices happen at compile time. From Rust and ML: `if` and `match` are expressions, and blocks `{ let ...; expr }` have a value. All of them fold before scheduling, because the SCSP DSP has no branches and an SCU branch belongs in `asm`. The four shifter modes form the one built-in enum. User enums and records are rejected for now: SCSP data is flat arrays and COEF slots, and records belong with the SCU vector and matrix types in U2.

Little ceremony. From Ruby: a newline ends a statement, commands take arguments without parentheses (`ring 16k`, `nop 2`, `align odd`), and blocks use braces. Each thing has one spelling, so sources, listings and `disasm` output look the same. Ruby's `do ... end`, `unless`, `#` comments and implicit returns from any statement are rejected.

The escapes stay literal. A line in `steps {}` is one DSP step, and each field sets bits and nothing else. `asm {}` holds scu-dsp-asm source unchanged. The new syntax drops ceremony around these blocks (`target`, `step`, `;`) but keeps the field text, so the text `disasm` prints for a step is the text the listing prints today.

## 2. Grammar

EBNF. `{ x }` is zero or more, `[ x ]` is optional. Terminals are in quotes.

### Lexical rules, both dialects

```
comment   = "//" ... end of line | "/*" ... "*/" ;
INT       = decimal | "0x" hex ;
REAL      = digits "." digits ;               (* a decimal point means a fraction where COEF is meant *)
STRING    = '"' { char | "\\" ( '"' | "\\" ) } '"' ;
IDENT     = letter { letter | digit | "_" } ;
punct     = ( ) [ ] { } , ; : @ = + - * / % & | ^ ~ ! < > += << >> .. |> -> => == != <= >= ;
sep       = ";" | NEWLINE ;
```

A newline ends a statement when the statement is complete and no `(` or `[` is open. Inside an unfinished statement (after a binary operator, `,`, `=`, `|>`, `->`, or before the `{` of a kernel body) a newline is white space. `;` still separates statements, so one-line forms such as `steps { @4 in = mixs[0]; @4 in = mixs[1] }` work. A statement may end directly before `}`.

### Shared core

```
const_decl = "const" IDENT "=" cexpr ;            (* top level; -D NAME=VALUE overrides it in every dialect *)
cexpr      = cor ;
cor        = cxor { "|" cxor } ;
cxor       = cand { "^" cand } ;
cand       = ccmp { "&" ccmp } ;
ccmp       = cshift [ ( "==" | "!=" | "<" | "<=" | ">" | ">=" ) cshift ] ;   (* 1 or 0 *)
cshift     = cadd { ( "<<" | ">>" ) cadd } ;
cadd       = cmul { ( "+" | "-" ) cmul } ;
cmul       = cunary { ( "*" | "/" | "%" ) cunary } ;
cunary     = [ "-" | "~" | "!" ] cprimary ;
cprimary   = INT | REAL | IDENT | "(" cexpr ")" | if_expr | match_expr ;
if_expr    = "if" cexpr block "else" ( block | if_expr ) ;
match_expr = "match" cexpr "{" arm { "," arm } [ "," ] "}" ;
arm        = pattern "=>" ( expr | block ) ;
pattern    = INT | INT ".." INT | "_" ;            (* a match needs "_" unless the INT patterns cover every case *)
block      = "{" { let_stmt sep } expr "}" ;      (* the value of a block is its last expression *)
for_stmt   = "for" IDENT "in" cexpr ".." cexpr "{" { stmt sep } "}" ;   (* end is exclusive; unrolled *)
let_stmt   = "let" IDENT "=" expr ;
```

Bit operators (`& | ^ ~ << >> %`) need integers. `if` and `match` conditions must fold to a constant; only the chosen branch is checked for terms and lowered.

### SCSP dialect (`.sdsp`)

A `.sdsp` file holds one step program or one kernel. A file with both a `kernel` and a `steps` block is an error.

```
sdsp_file   = program | kernel_file ;

program     = { prog_item sep } ;
prog_item   = const_decl | name | ring | hdr | coef_decl | madrs_decl | steps ;
name        = "name" STRING ;                     (* EXB header text, up to 32 bytes *)
ring        = "ring" cexpr [ "k" ] ;              (* 8k, 16k, 32k or 64k words *)
hdr         = "hdr" "[" cexpr "]" "=" cexpr ;     (* header bytes 33..63 *)
coef_decl   = "coef" slot "=" cexpr ;
madrs_decl  = "madrs" slot "=" cexpr ;
slot        = "[" cexpr "]" | IDENT [ "@" cexpr ] ;   (* no slot number: lowest free *)

steps       = "steps" "{" { step_line sep } "}" ;
step_line   = [ "@" cexpr ] ( "raw" INT | field { "," field } )
            | "nop" [ cexpr ]
            | "align" "odd" ;
field       = "in" "=" ( "mems" | "mixs" | "exts" ) "[" cexpr "]"
            | "acc" "=" xsrc "*" ysrc [ ( "+" | "-" ) bsrc ]
            | "y" "=" "in"
            | "temp" "[" cexpr "]" "=" "out"
            | "efreg" "[" cexpr "]" "+=" "out"
            | "frc" "=" "out"
            | "adrs" "=" ( "in" | "out" )
            | ( "mrd" | "mwt" ) maddr { "table" | "nofl" | "adreb" | "nxadr" }
            | "mems" "[" cexpr "]" "=" "mem"
            | "shift" shiftmode ;
xsrc        = "in" | "temp" "[" cexpr "]" ;
ysrc        = "frc" | "coef" "[" cexpr "]" | IDENT | "yhi" | "ylo" ;     (* IDENT: a COEF name *)
bsrc        = "acc" | "temp" "[" cexpr "]" | "0" ;
maddr       = "madrs" "[" cexpr "]" | IDENT ;                           (* IDENT: a MADRS name *)
shiftmode   = "clamp" | "x2clamp" | "x2wrap" | "wrap" ;

kernel_file = { const_decl sep | fn_decl sep } kernel ;
fn_decl     = "fn" IDENT "(" [ fparam { "," fparam } ] ")" "=" ( expr | block ) ;
fparam      = IDENT ":" ( stream_type | coef_type | "val" ) ;          (* val: a sum of terms *)
kernel      = "kernel" IDENT "(" kparam { "," kparam } ")" "->" outputs body ;
kparam      = IDENT ":" ( stream_type | coef_type ) ;
outputs     = oparam | "(" oparam { "," oparam } ")" ;
oparam      = IDENT ":" stream_type ;
stream_type = ( "i16" | "f16" ) [ "[" cexpr "]" ] ;                    (* f16 is refused until S2b *)
coef_type   = [ "shared" ] "coef" { "[" cexpr "]" } ;
body        = "{" { stmt sep } "}" ;
stmt        = const_decl | let_stmt | for_stmt | assign ;
assign      = IDENT [ "[" cexpr "]" ] "=" expr ;
expr        = sum { "|>" stage } ;
stage       = IDENT [ "(" [ expr { "," expr } ] ")" ] ;               (* a fn call, or a shiftmode as the last stage *)
sum         = term { ( "+" | "-" ) term } ;
term        = factor [ "*" factor ] ;
factor      = [ "-" ] ( cprimary | ref | call | "(" expr ")" | block ) ;
ref         = IDENT { "[" cexpr "]" } ;           (* input, coef parameter, let name or fn parameter *)
call        = IDENT "(" [ expr { "," expr } ] ")" ;
```

Kernel rules, all as today: a term is one coefficient (a number or a `coef` element) times one input element; a `coef` alone is that coefficient times avr's constant word; two inputs cannot be multiplied; a bare number is not a term; a subtracted uniform is refused. A `let` or `fn` result is a sum of terms and goes into a sum whole, under the same rules as writing its terms out. A shift stage sets `Chain::shift` and may only end the expression of an output; without one the output uses `clamp`. The order of the `coef` parameters gives the logical uniform numbers in the header, and the order of streams gives the input and output element numbers.

### SCU dialect (`.udsp`, `.asm`)

```
udsp_file = { const_decl sep | asm_block } ;      (* at least one asm block *)
asm_block = "asm" "{" ASM_TEXT "}" ;
ASM_TEXT  = scu-dsp-asm source up to the matching "}", ignoring braces in ";" comments ;
asm_file  = ASM_TEXT ;                            (* a plain .asm file *)
```

A `.udsp` constant becomes `NAME = value` for the assembler and `#define STEM_NAME` in the header, as today. Line numbers in errors are `.udsp` lines. `kernel` stays an unknown statement in `.udsp` until U2.

## 3. Worked examples

### std/transform.sdsp

```
// 3x4 matrix transform of one vertex: o = M * (v, 1). Each lane has its own matrix, as avr's geometry program does.
// COEF is value * 32768 (0x4000 is 0.5); the translation column is in output units * 128.
kernel transform(v: i16[3], m: coef[3][4]) -> o: i16[3] {
    for r in 0..3 {
        o[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3]
    }
}
```

### std/light.sdsp

```
// Diffuse term of one normal: shade = l . n + ambient. The light and the ambient term are the same for every lane,
// so they are shared and take no per-lane COEF. Add a bias or clamp on the SH-2: the DSP only sums terms.
kernel light(n: i16[3], l: shared coef[3], ambient: shared coef) -> shade: i16 {
    shade = l[0] * n[0] + l[1] * n[1] + l[2] * n[2] + ambient
}
```

### std/scale_bias.sdsp

```
// o = k * v + b for each of three components, with one scale and one bias per lane.
kernel scale_bias(v: i16[3], k: coef, b: coef) -> o: i16[3] {
    for i in 0..3 {
        o[i] = k * v[i] + b
    }
}
```

### std/lerp.sdsp

```
// o = s * a + t * b, with s = 1 - t supplied by the caller (COEF cannot hold 1.0, so s and t are 0.99976 at most).
kernel lerp(a: i16[3], b: i16[3], s: shared coef, t: shared coef) -> o: i16[3] {
    for i in 0..3 {
        o[i] = s * a[i] + t * b[i]
    }
}
```

### std/half.sdsp

```
// o = 2 * (0.375 * x - 0.25 * y): two literal coefficients, then the shifter doubles and saturates.
kernel half(x: i16, y: i16) -> o: i16 {
    o = 0.375 * x - 0.25 * y |> x2clamp
}
```

### Pipeline: bright.sdsp

```
// shade = 2 * (l . n + ambient), saturated. Both fns inline, so the lane has the same MAC steps as light.sdsp.
fn dot3(v: i16[3], w: coef[3]) = w[0] * v[0] + w[1] * v[1] + w[2] * v[2]
fn bias(s: val, b: coef) = s + b

kernel bright(n: i16[3], l: shared coef[3], ambient: shared coef) -> shade: i16 {
    shade = n |> dot3(l) |> bias(ambient) |> x2clamp
}
```

`n |> dot3(l)` is `dot3(n, l)`. A compile-time choice uses `match` on a constant that `-D` can set:

```
const TAPS = 2                                    // srldspc build -D TAPS=1
o = match TAPS { 1 => 0.5 * a, _ => 0.25 * a + 0.25 * b }
```

### A steps program: tests/good/readme.sdsp

```
// The example from the README. It must keep building.
name "demo"                     // EXB header text, up to 32 bytes
ring 16k                        // 8k, 16k, 32k or 64k words (RBL)
const GAIN = 0.5
coef half = GAIN                // lowest free COEF slot; coef[7] = 0.25 and coef q @7 = 0.25 pick the slot
madrs tap = 0x1000              // integers are raw; a decimal point means a fraction (COEF only)

steps {
    @0 in = mixs[0], acc = in * half              // X * Y; no B means + 0
    @1 temp[2] = out                              // store the previous step's ACC through the shifter
    @5 mrd tap adreb nxadr                        // memory operations only on odd steps
    @7 mems[3] = mem, acc = temp[2] * coef[7] - acc, shift x2clamp
    @9 efreg[1] += out, mwt madrs[9] table nofl
    nop 2; align odd                              // skip 2 steps, then to the next odd step
    raw 0x0000A80000020000                        // a whole word, for anything the fields cannot say
}
```

`disasm` prints the same shape: `name`, `ring`, `hdr[n] = v`, `coef[n] = 0xHHHH   // 0.xxxx`, `madrs[n] = 0xHHHH`, then `steps { @N fields }` with one pinned line per non-zero word.

### tests/good/scale.udsp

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

Only the `;` after each `const` goes. The asm block is unchanged.

## 4. Mapping from the current syntax

| Current | New | Note |
| --- | --- | --- |
| `target scsp;` | removed | The extension picks the dialect. `asm {}` in a `.sdsp` file names the right target |
| `name "x";` | `name "x"` | |
| `ring 16k;` | `ring 16k` | |
| `hdr[40] = 1;` | `hdr[40] = 1` | |
| `const N = e;` | `const N = e` | `-D N=V` now overrides a source `const` in `.sdsp` too (today the source wins there) |
| `coef half = 0.5;`, `coef q @7 = 0.25;`, `coef[7] = 0.25;` | same, no `;` | |
| `madrs tap = 0x1000;`, `madrs t @9 = ...;`, `madrs[9] = ...;` | same, no `;` | |
| `step @N fields;` / `step fields;` | `@N fields` / `fields` | One line per step |
| `in = mixs[n]` | same | Also `mems[n]`, `exts[n]` |
| `acc = X * Y + B` | same | |
| `temp[n] = out` | same | |
| `efreg[n] += out` | same | |
| `frc = out` | same | |
| `adrs = in`, `adrs = out` | same | |
| `mrd`/`mwt m adreb nxadr` | same | |
| `mrd m +adrs +1` | `mrd m adreb nxadr` | Aliases dropped: one spelling, the one `disasm` prints |
| `mems[n] = mem` | same | |
| `shift x2clamp` (step field) | same | |
| `shift x2` | `shift x2clamp` | Alias dropped |
| `nop 2;`, `align odd;` | `nop 2`, `align odd` | |
| `step raw 0x...;` | `raw 0x...` | |
| `kernel k(in v: i16[3], out o: i16[3], uniform m: coef[3][4])` | `kernel k(v: i16[3], m: coef[3][4]) -> o: i16[3]` | Several outputs: `-> (o: i16[3], w: i16)` |
| `in x: i16` | `x: i16` | |
| `out o: i16[3]` | `-> o: i16[3]` | |
| `uniform m: coef[3][4]` | `m: coef[3][4]` | |
| `shared uniform l: coef[3]` | `l: shared coef[3]` | |
| `o = sum shift x2clamp;` | `o = sum \|> x2clamp` | |
| `for i in 0..n { }` | same | |
| none | `let`, `fn`, `\|>`, `if`, `match` | All fold at compile time |
| `-D NAME=VALUE` | same | Overrides a `const` in every dialect |
| `.udsp` `const N = e;` | `const N = e` | `;` still accepted |
| `asm { }`, plain `.asm` | same | |

## 5. Test impact

Messages keep the form `file:line:col: error: <rule or subject>: <detail>`. No expected substring in any fixture changes. Three message tails change because their hints quote old syntax: the kernel coefficient range hint and the input-alone hint say `|> x2clamp` in place of `shift x2clamp`, and the `.udsp` const error loses "missing ; after const" (no fixture tests it).

### Section 1: round trip (7 SEGA images, avr geometry 1/3/5)

No fixture. `disasm` output loses `target scsp;`, the `step` keyword and `;`. The step text comes from `stepText`, which keeps its field text, and its self-check parses `@N text` in place of `step @N text;`. The `Program` is unchanged, so the bytes match by construction.

### Section 2: refused sources

`tests/bad/*.sdsp`: every file drops the `target scsp;` line and the `step` keyword. Expected messages stay.

| Fixture | New body | Expect |
| --- | --- | --- |
| adrs_in | `steps { @1 adrs = in, shift wrap }` | adrs = in cannot use |
| adrs_out | `steps { @1 adrs = out }` | needs 'shift wrap' |
| coef_range | `coef[0] = 1.5` | outside [-1, 1) |
| coef_twice | `coef[3] = 0.5` / `coef[3] = 0.25` | COEF 3 is already set |
| dup_field | `steps { @0 in = mixs[0], in = mixs[1] }` | in is set twice |
| even_mem | `steps { @2 mrd madrs[0] }` | odd steps |
| mixs_range | `steps { @0 in = mixs[16] }` | MIXS index 16 is out of range |
| raw_mixed | `steps { @0 raw 0x1234, in = mixs[0] }` | raw must be the only field |
| ring_size | `ring 12k` | ring size must be |
| step_range | `steps { @200 in = mixs[0] }` | out of range |
| step_twice | `steps { @4 in = mixs[0]; @4 in = mixs[1] }` | already written |
| tra_conflict | `steps { @0 acc = temp[3] * frc + temp[5] }` | TRA: temp[3] and temp[5] in one step |
| two_mem | `steps { @1 mrd madrs[0], mwt madrs[1] }` | memory operation is set twice |
| unknown_field | `steps { @0 frob = 3 }` | unknown field |
| unknown_name | `steps { @0 in = mixs[NOPE] }` | unknown name |
| wrong_target | `asm { end }` | target |

wrong_target is the one fixture whose body changes meaning, because `target` no longer exists. Its new message is `asm { } holds SCU code: .sdsp files target the SCSP; move it to a .udsp file`, which still contains the expected word.

`tests/bad_kernel/*.sdsp`: every signature changes; bodies and messages stay.

| Fixture | New source | Expect |
| --- | --- | --- |
| assigned_twice | `kernel k(x: i16) -> o: i16 { o = 0.5 * x; o = 0.25 * x }` | assigned twice |
| bare_number | `kernel k(x: i16) -> o: i16 { o = 0.5 * x + 3 }` | a bare number is not a term |
| coef_range | `kernel k(x: i16) -> o: i16 { o = 1.5 * x }` | outside [-1, 1) (hint now says `\|> x2clamp`) |
| f16 | `kernel k(x: f16) -> o: i16 { o = 0.5 * x }` | f16 elements are not supported yet |
| index_range | `kernel k(v: i16[3]) -> o: i16 { o = 0.5 * v[3] }` | index 3 is out of range |
| input_alone | `kernel k(x: i16) -> o: i16 { o = x }` | an input alone needs a coefficient (hint now says `\|> x2clamp`) |
| sub_uniform | `kernel k(x: i16, u: coef) -> o: i16 { o = 0.5 * x - u * x }` | a subtracted uniform is not supported |
| too_big | `kernel k(a: i16[16]) -> o: i16[15] { for i in 0..15 { o[i] = 0.5 * a[0] } }` | does not fit the DSP even with one lane |
| two_inputs | `kernel k(a: i16[2]) -> o: i16 { o = a[0] * a[1] }` | two inputs cannot be multiplied |
| two_kernels | two lines of `kernel k(x: i16) -> o: i16 { o = 0.5 * x }` (second named j) | one kernel per file |
| unassigned | `kernel k(x: i16) -> o: i16[2] { o[0] = 0.5 * x }` | is never assigned |
| unknown_name | `kernel k(x: i16) -> o: i16 { o = q * x }` | unknown name 'q' |
| write_input | `kernel k(x: i16) -> o: i16 { x = 0.5 * x }` | is an input and cannot be written |

New fixtures for the new rules, one each: `bad/old_step.sdsp` (`steps { step @0 in = mixs[0] }`, expect `'step' is gone`), `bad_kernel/old_param.sdsp` (`in x: i16`, expect `the type says`), `bad_kernel/shift_not_last.sdsp` (`o = 0.5 * x |> x2clamp |> clamp`, expect `a shift mode ends the pipeline`), `bad_kernel/shared_stream.sdsp` (`x: shared i16`, expect `only a coef can be shared`), `bad_kernel/match_default.sdsp` (no `_` arm, expect `match needs a '_' arm`) and `bad_kernel/kernel_and_steps.sdsp` (expect `a kernel and a steps block`). `tests/good/bright.sdsp`, the pipeline example, must build to the same lane words as `light` with `|> x2clamp` written out.

### Section 3: names listing and readme

`tests/good/names.sdsp` drops `target scsp;`, the `step` keyword, `;`, and the aliases (`+adrs +1` becomes `adreb nxadr`, `shift x2` becomes `shift x2clamp`). With the `target` line gone, every later line moves up by one, so `tests/good/names.lst` changes only in its `; line N` comments: 12, 13, 16, 17, 18 become 11, 12, 15, 16, 17. The words and the step text stay. `tests/good/readme.sdsp` becomes the example in section 3 of this document. The `-D UNUSED=1` and `--nofl-bit 15` checks need no change.

### Section 4: run

`tests/good/gain.sdsp` becomes:

```
// Halves MIXS[0] and sends it to EFREG[0]. An impulse of 32767 must come out as 16383.
coef half = 0.5
steps {
    @0 in = mixs[0], acc = in * half
    @1 efreg[0] += out
}
```

The DLY check reads the EXB image and does not change.

### Section 5: kernels

The five `std/*.sdsp` files become the forms in section 3 of this document. Kernel names, uniform names and their order stay, so the generated headers (`SRLDSP_TRANSFORM_UNIFORM_M` and the rest), `tests/kernel_test.c` and the `lanes: 5` report check do not change.

### Section 6: SCU

No change is needed. `winder.asm`, `winder2.asm`, `udiv.asm`, the generated `long.udsp` and `wrap.udsp`, and all of `tests/bad_scu/*.udsp` keep their text and messages, because `;` after `const` stays legal. `tests/good/scale.udsp` drops its `;` for style; its header checks (`SRLDSP_SCALE_WORDS 22`, `SCALE_COUNT 16LL`, `-D COUNT=8`) stay.

## 6. Decisions and open questions

### Decisions taken

1. Types pick storage (`i16` stream, `coef` slot, `shared coef` one slot), so `in`, `out` and `uniform` go: the signature reads like a function and the backend already sorts parameters into ins, outs and uniforms.
2. A newline ends a statement and `;` stays legal: sources lose noise, and every one-line fixture and every current `.udsp` file still parses.
3. The steps field text does not change, only the `step` keyword and `;` around it: `stepText`, listings and the disasm round trip stay bit-exact by construction.
4. Aliases `+adrs`, `+1` and `x2` go: one spelling per bit keeps sources, listings and `disasm` output identical.
5. `target` goes: the extension already picks the dialect, and a misplaced `asm {}` gets a clearer error than a wrong target name.
6. Kernel shift moves from a `shift` suffix to a final `|> x2clamp` stage: it reads as the last thing done to the value, while the `shift` field stays in `steps` because it names bits.
7. `let`, `fn`, `|>`, `if` and `match` fold in the front end: they fill the same `Kernel` chains, so the scheduler sees nothing new.
8. `-D` overrides a `const` in every dialect: today `.udsp` and `.sdsp` disagree, and an override that the source can undo is a trap.
9. One file holds one program or one kernel: the lane scheduler cannot place a fixed `steps` unit inside a lane without a redesign.
10. Traits, user enums, records and generics are left out: none has a job in the SCSP dialect today, and records arrive with U2's vector types.

### Open questions for Sir

1. Should `fn` and `|>` ship with this change or wait for S2b's non-linear helpers? With only linear terms they save typing but add no power. I recommend shipping them now, since the front end is being rewritten anyway and `std/` can use them from the start.
2. Should the parser accept the old syntax for one release, with a warning per construct? I recommend a hard switch: every `.sdsp` and `.udsp` file is in this module, and the generated headers do not change.
3. Should a kernel file be allowed to hold a `steps {}` block placed by hand beside the lane (plan section 5 suggests the scheduler treat it as a fixed unit)? I recommend no for now (decision 9), and revisiting it with audio `effect` blocks in S3, which need the scheduler change anyway.
