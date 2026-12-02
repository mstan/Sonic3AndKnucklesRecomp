# Releasing the Sonic 3 family

Use the shared engine pipeline for Sonic3Recomp, Sonic3KRecomp and
SonicAndKnucklesRecomp. Release only from a clean, committed default-branch
checkout with recursive dependencies initialized. Merge the engine first and
pin the title to its actual default-branch commit before producing packages.
Keep cartridge images, extracted content, generated C, saves and settings out
of the release payload. Preserve repository visibility.

## Build an optimized candidate

Python 3, Git, CMake 3.24 or newer and Ninja are required. Windows uses MinGW-w64;
Linux uses a native GCC/Clang toolchain and SDL2 development files. See
[docs/BUILDING.md](docs/BUILDING.md) for source setup and image identities.

For example, build Sonic 3 with its original, unchanged image:

```sh
python segagenesisrecomp/tools/build_title.py --title . --program Sonic3Recomp --rom /path/to/sonic3.bin --build-dir /path/to/build-release --profile release
```

Repeat for Sonic3KRecomp and SonicAndKnucklesRecomp with their matching images,
or build the three together as described in the build guide. The manifest's
version is the source of the embedded version. Quick trees and LLE builds
cannot be packaged as player releases.

## Package on the target host

Create one archive per selected program. The shared packager builds frozen
converter tools from their tracked sources; install its pinned tool dependencies
from `segagenesisrecomp/tools/release/requirements.txt` in the build environment.

Windows ZIP example:

```sh
python segagenesisrecomp/tools/package_title.py --title title.json --build-dir /path/to/build-release --platform windows --program Sonic3Recomp --output /path/to/artifacts/Sonic3Recomp-windows-x64-v0.8.22.zip
```

Linux AppImage example, run on the Linux build host:

```sh
python segagenesisrecomp/tools/package_title.py --title title.json --build-dir /path/to/build-release --platform linux --format appimage --program Sonic3Recomp --output /path/to/artifacts/Sonic3Recomp-linux-x86_64-v0.8.22.AppImage
```

Use the current manifest version in output names. `--format tar` produces a
Linux archive with relative launch wrappers instead of an AppImage. Repeat
with each other program name; shared Windows ZIP packaging can also select
multiple programs. The Linux build host determines the minimum system-library
baseline, so choose a builder compatible with the intended target.

`distribution.resources` declares the shared README, selected variant README
and feature guides. `substitute_version` replaces `@VERSION@` only in staged
text. The engine adds launcher assets, feedback/replay tools, dependency notices
and build/source identities. No package is assembled by copying an entire build
folder, and source resources are not changed while staging.

## Delivery

Review the emitted source identities, checksum, runtime closure and package
contents. Preserve accepted individual gameplay and sound results; packaging
must not create a duplicate listening or gameplay gate. Publish only when the
release is authorized, from the exact merged source commit, and verify uploaded
asset hashes. Keep one current archive per game in delivery folders and preserve
players' saved settings and native saves when replacing it.
