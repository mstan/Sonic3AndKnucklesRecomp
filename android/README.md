# Sonic 3 family on Android

This directory declares cartridge metadata and title-specific converter
assets for the engine's shared Android runner and recomp-ui launcher.

```sh
python segagenesisrecomp/tools/build_title.py --title . --platform android \
  --rom /path/to/original-sonic3k.bin --prefix sonic3k \
  --target Sonic3KRecomp --android-mode sonic3k --android-sdk "$ANDROID_HOME" \
  --build-dir /path/to/build/android-sonic3k --android-abi arm64-v8a --jobs 3
```

For Sonic 3 use mode/prefix `sonic3`, target `Sonic3Recomp` and its original
2 MiB cartridge. For Sonic & Knuckles use mode/prefix `sandk`, target
`SonicAndKnucklesRecomp` and its original 2 MiB cartridge. Each app requires
only its selected original cartridge. The three apps have distinct IDs;
quick builds add `.qa` to preserve the installed player apps' data.

Select the original cartridge in the app, then use Mods for owned-media
campaigns, donor soundtracks and custom music. Document selection and Python
conversion are shared engine mechanisms; this title supplies its converters.

The shared `segacd.owned_media` package handles disc containers, ISO files and
CD audio tracks. The engine stages it alongside the title's campaign recipes
and data; no title-owned disc parser is needed.

See the engine's [Android guide](../segagenesisrecomp/docs/ANDROID.md) for
prerequisites, caches, packaging and signing. Build and device review results
must be recorded separately.
