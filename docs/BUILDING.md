# Building from source

Run these commands from the repository root. The title manifest supplies the
three programs' data; the pinned Genesis engine owns the build pipeline.

## Prerequisites and source

Use Python 3, Git, CMake 3.24 or newer and Ninja. Windows uses a MinGW-w64
compiler; Linux uses GCC or Clang with SDL2 development files, and macOS uses
Apple Clang with SDL2. Initialize the pinned source dependencies:

```sh
git clone --recursive https://github.com/mstan/Sonic3AndKnucklesRecomp.git
cd Sonic3AndKnucklesRecomp
```

For an existing clone, run `git submodule update --init --recursive`.
Generated C, extracted content and cartridge images stay out of source control.

The combined cartridge and Sonic & Knuckles builds use stable Rust and Cargo
for the shared Kosinski and Enigma decoders. For MinGW install the
`x86_64-pc-windows-gnu` Rust target.

## Select a program and its image

Supply the original, unchanged image for each selected program. The build
command accepts paths outside the repository; placing a ROM in the source tree
is unnecessary.

| Program | Image |
|---|---|
| Sonic3Recomp | Sonic the Hedgehog 3 (USA), CRC32 `9BC192CE` |
| Sonic3KRecomp | Sonic 3 & Knuckles combined cartridge, 4 MiB |
| SonicAndKnucklesRecomp | Sonic & Knuckles cartridge, 2 MiB |

For one program, run:

```sh
python segagenesisrecomp/tools/build_title.py --title . --program Sonic3Recomp --rom /path/to/sonic3.bin --build-dir /path/to/build
```

To build all three programs, provide images in `title.json` program order:

```sh
python segagenesisrecomp/tools/build_title.py --title . --rom /path/to/sonic3.bin --rom /path/to/sonic3k.bin --rom /path/to/sandk.bin --build-dir /path/to/build
```

Programs and their staged runtime resources appear in the build's `bin/`
directory. Open the desired program and select its matching image in the
launcher. The original on-disk image is not modified.

## Build selections

The default is the quick HLE development profile. Native Z80 instruction
bodies are generated from the cartridge and title recipe by the shared engine;
unknown or modified instructions use the counted interpreter fallback. An
external static-Z80 capture or per-title runtime switch is not required.

Use `--profile release` for optimized release builds. Debug rings are enabled
by the quick profile and disabled by the release profile. LLE is the separate
named `--execution lle` build selection. Use that selection only for work that
explicitly needs the LLE reference.

To qualify a development engine checkout, pass `--engine /path/to/engine`.
Direct CMake users can set `-DGENESIS_RECOMP_ROOT=/path/to/engine`; an
`engine-local` directory is not selected automatically. Committed title pins
must point to a commit on the engine's default branch.

See [RELEASING.md](../RELEASING.md) for source-based packaging. The title owns
its hook bodies, ROM identity/discovery inputs, converter data and manifest;
shared launch, generation, build and packaging mechanisms belong in the engine.
