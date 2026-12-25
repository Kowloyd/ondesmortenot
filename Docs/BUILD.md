# Izgradnja

JUCE se preuzima automatski. Ako ga već imate, dodajte `-DONDES_JUCE_PATH=/putanja/do/JUCE`.

## macOS

Potrebni su Xcode (ili Command Line Tools) i CMake.

    cmake -B build -G Xcode
    cmake --build build --config Release

Rezultat je univerzalni paket (arm64 + x86_64), najstariji podržani sistem je macOS 10.15.
Samo za jednu arhitekturu: `-DCMAKE_OSX_ARCHITECTURES=arm64`.

- VST3 ide u `~/Library/Audio/Plug-Ins/VST3`
- AU ide u `~/Library/Audio/Plug-Ins/Components`, provjera: `auval -v aumu Ondx Onda`

## Windows

Potrebni su Visual Studio 2022 sa paketom *Desktop development with C++* i CMake.

    cmake -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release

VST3 ide u `C:\Program Files\Common Files\VST3`.

## Linux (Ubuntu / Debian)

    sudo apt install build-essential cmake ninja-build git libasound2-dev libjack-jackd2-dev libfreetype-dev \
      libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
      libxrender-dev libglu1-mesa-dev mesa-common-dev
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

VST3 ide u `~/.vst3`. Pri izgradnji na sistemu bez ALSA zaglavlja samostalna aplikacija nema zvučni izlaz.

## Opcije

| Opcija | Podrazumijevano | Značenje |
|---|---|---|
| `ONDES_BUILD_PLUGIN` | ON | OFF gradi samo jezgro i njegove testove, bez JUCE-a |
| `ONDES_BUILD_TESTS` | ON | Automatski testovi |
| `ONDES_INSTALL_PLUGIN` | OFF | Kopira plugin u korisnički folder poslije izgradnje |

## Testovi i profilisanje

    ctest --test-dir build -C Release --output-on-failure
    ./build/ondes_core_tests --bench        # opterećenje procesora sa osam glasova
    ./build/ondes_core_tests Ribbon         # samo jedna grupa testova
    ./build/ondes_calibrate_presets > Source/Core/FactoryTrims.h   # poslije izmjene fabričkih presetova
