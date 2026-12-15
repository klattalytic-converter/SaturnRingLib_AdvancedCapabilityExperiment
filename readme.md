<h1 align="center" id="heading">Saturn Ring Library</h1>
<p align="center">
 Easy to use SGL wrapper written in C++</br>
 <a href="https://srl.reye.me/"><b>Documentation</b></a></br></br>
 <img src="https://github.com/ReyeMe/SaturnRingLib/blob/main/Documentation/resources/srl_logo.png"></br></br>
 <a href="https://github.com/ReyeMe/SaturnRingLib/issues">
    <img src="https://img.shields.io/github/issues/ReyeMe/SaturnRingLib.svg" alt="Issues"/>
  </a>
  <a href="https://github.com/ReyeMe/SaturnRingLib/commits/main">
    <img src="https://img.shields.io/github/last-commit/ReyeMe/SaturnRingLib/main.svg" alt="Last commit"/>
  </a>
</p>

<div align="center">
  <table>
    <tr>
      <th colspan=4 style="text-align:center;">Brought to you by</th>
    </tr>
    <tr>
      <td><a href="https://github.com/ReyeMe" target="_blank"><img src="https://github.com/ReyeMe.png" width="32px;"/></a></td>
      <td><a href="https://github.com/ReyeMe" target="_blank">ReyeMe</a></td>
      <td><a href="https://github.com/robertoduarte" target="_blank"><img src="https://github.com/robertoduarte.png" width="32px;"/></a></td>
      <td><a href="https://github.com/robertoduarte" target="_blank">robertoduarte</a></td>
    </tr>
    <tr>
      <td><a href="https://github.com/seven-shades" target="_blank"><img src="https://github.com/seven-shades.png" width="32px;"/></a></td>
      <td><a href="https://github.com/seven-shades" target="_blank">7shades</a></td>
      <td><a href="https://github.com/willll" target="_blank"><img src="https://github.com/willll.png" width="32px;"/></a></td>
      <td><a href="https://github.com/willll" target="_blank">willll</a></td>
    </tr>
    <tr>
      <td><a href="https://github.com/nemesis-saturn" target="_blank"><img src="https://github.com/nemesis-saturn.png" width="32px;"/></a></td>
      <td><a href="https://github.com/nemesis-saturn" target="_blank">nemesis-saturn</a></td>
      <td><a href="https://github.com/jae686" target="_blank"><img src="https://github.com/jae686.png" width="32px;"/></a></td>
      <td><a href="https://github.com/jae686" target="_blank">jae686</a></td>
    </tr>
  </table>
</div>

## About this fork
This is an experimental fork of [ReyeMe/SaturnRingLib](https://github.com/ReyeMe/SaturnRingLib). It tracks upstream and adds extra modules and build features that upstream does not carry. Upstream's licence and credits stay as they are.

### Credits for the extra modules
- **libavr** (`modules_extra/avr`): JollyRodgerXP, [Jollyrogerxp/AVR](https://github.com/Jollyrogerxp/AVR). MIT, see `modules_extra/avr/LICENSE.txt`.
- **CalyPonè** (`modules_extra/calypone`): Ponut64, [ponut64/SCSP_poneSound](https://github.com/ponut64/SCSP_poneSound), and Neosquid, [Teuthida255/Tethys](https://github.com/Teuthida255/Tethys). MIT, see `modules_extra/calypone/LICENSE`.
- **scu-dsp-asm** (inside `modules_extra/scudsp`): buhman, [buhman/scu-dsp-asm](https://github.com/buhman/scu-dsp-asm), used with the author's credit. See `modules_extra/scudsp/NOTICE.md`.
- The SCSP DSP model in `modules_extra/avr/test` follows MAME's `scspdsp.cpp` (ElSemi and R. Belmont, BSD-3-Clause). See `modules_extra/avr/test/NOTICE.md`.
- **SEQ/TON music** (`SRL_ENABLE_AUDIO_SEQ_SUPPORT`, `Samples/Sound - SEQ`, `tools/scripts/SEQ_TON_MAP_Tools`): Frogbull, [Frogbull/SaturnRingLib](https://github.com/Frogbull/SaturnRingLib); the MIDI converter is based on [mid2seq](https://github.com/jfsantos/mid2seq) by João Felipe Santos. See `tools/scripts/SEQ_TON_MAP_Tools/NOTICE.md`.
Each module's own `NOTICE.md` or `LICENSE` says what was changed.

What differs from upstream:

- `modules/sgl/SRC/srl_malloc.cxx` is built into every project. It provides `malloc`, `free`, `calloc`, `realloc`, `memalign` and the nothrow and aligned forms of `new`/`delete` on the SRL heap, so library code that allocates never pulls in newlib's heap. Alignment above 4 bytes is not supported: those calls return null, and aligned `new` halts with a message. If newlib's `_sbrk` is ever called, the program halts with a message.
- `SRL_SCSP_OWNER` is reset in `shared.mk` before modules load. Modules that take over the sound chip (avr, calypone) use it to refuse to build together.
- `SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1` (makefile) makes the SGL sound driver load `CUSTOM.MAP` instead of `BOOTSND.MAP`, for SEQ/TON music. From Frogbull's fork, with its sample and tools.
- Extra modules live in `modules_extra/<name>/` and are enabled with `MODULES_EXTRA = <name>` in a project makefile. They are being added one at a time; see the pull request list for what has landed.

To pull in upstream changes, add `ReyeMe/SaturnRingLib` as a remote and merge its `main`.

## Getting started
### Installing SRL
#### Download
<details>
    <summary>Using pre-packaged release</summary>

Go to the [Releases](https://github.com/ReyeMe/SaturnRingLib/releases) section and download latest .zip release.

</details>
<details>
    <summary>Using git repository</summary>
Clone git repository by using:

```
git clone --recurse-submodules https://github.com/ReyeMe/SaturnRingLib.git
```

> __Note:__ It is important to not forget the ``--recurse-submodules`` otherwise some submodules (SaturnMath++ and TLSF memory allocator) will not get downloaded.
</details>

#### Setting up
1. Download toolchain. This can be done by running ``setup_compiler.bat``.  
2. Download <a href="https://mednafen.github.io/" target="_blank">mednafen</a> and put it into ``emulators/mednafen/`` folder (or install it with a package manager if on linux).  
You will also need to obtain bios file (``mpr-17933.bin``) and put it in the mednafen ``firmware`` folder. 

> __Note:__ ``.bat`` scripts used within SRL can be run natively on Windows, Linux or Mac.
<details>
  <summary>Linux dependencies</summary>

Use your preferred package manager to install the following:
- `make` - for compilation
- `unzip` - used during compiler installation
- `wget` - to download the compiler
- `sox` - to convert audio
    - `libsox-fmt-mp3` - for sox to support mp3 files
- `xorriso` - to build cue/bin

</details>

#### Build and run samples
Samples and project in SRL can be build and run from VSCode or manually by starting ``.bat`` scripts in the sample/project directory
<details>
    <summary>With VSCode (recommended)</summary>

1. Open the folder of a project/sample (folder contains .vscode sub folder) with VSCode.  
2. Open tasks menu using ``CTRL+SHIFT+B``.
3. Click on one of the ``compile`` tasks to build the project, or ``run with`` task to start emulator.  
Projects can be compiled with DEBUG or RELEASE target.

</details>
<details>
    <summary>Manually</summary>

1. Open the folder of a project/sample.
2. To build just run ``compile.bat`` or to run a built project in an emulator use one of the ``run with`` ``.bat`` files.

</details>

#### Creating a project
To create a new custom project just copy one of the samples to the projects folder.  
The name of the project can than be changed within the ``makefile``.

<a href="https://github.com/jae686/srl-tutorials/blob/main/README.md" target="_blank">
  <img src="https://img.shields.io/badge/Check out tutorial series by jae686 for more.-blue" alt="Check out tutorial series by jae686 for more."/>
</a>

# Contributing 
<a href="https://github.com/ReyeMe/SaturnRingLib/blob/main/.github/CONTRIBUTING.md">
  <img src="https://img.shields.io/badge/PRs-welcome-blue" alt="PRs Welcome"/>
</a>

Contributions are welcome! Please read our [Contributing Guidelines](https://github.com/ReyeMe/SaturnRingLib/blob/main/.github/CONTRIBUTING.md) before submitting an issue or a pull request.