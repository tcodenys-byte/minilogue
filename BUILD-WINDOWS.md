# Building mlxd on Windows

## What you need (once)

1. **Visual Studio 2022 or 2026** (Community is fine) with *Desktop development with C++*.
2. **CMake 3.22+** and **Git** (both come with Visual Studio).
3. An internet connection for the first configure (CMake downloads JUCE 8, ~150 MB).

## Build

From an **x64 Native Tools Command Prompt for VS**:

```
cmake -S plugin -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mlxd_VST3 mlxd_Standalone
```

(Or with the Visual Studio generator: `cmake -S plugin -B build -A x64`, then
`cmake --build build --config Release --target mlxd_VST3`.)

Results:

- `build\mlxd_artefacts\Release\VST3\mlxd.vst3` — copy this folder to `C:\Program Files\Common Files\VST3\`
- `build\mlxd_artefacts\Release\Standalone\mlxd.exe`

## Tests

- `-DMLXD_BUILD_TESTS=ON` builds `mlxd_render`, which renders a program to a WAV without the plugin:
  `mlxd_render <Prog_000.prog_bin | init> out.wav [--seq] [--sr 44100] [--osc <unpacked unit folder>] [--set field=value]`
- `tests/cpu/run.sh` (Linux/macOS with `arm-none-eabi-gcc`) checks the ARM interpreter against native code.
