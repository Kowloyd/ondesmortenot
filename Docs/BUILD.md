# Izgradnja

JUCE se preuzima automatski. Ako ga već imate, dodajte `-DONDES_JUCE_PATH=/putanja/do/JUCE`.

## macOS i Xcode

Potrebni su Xcode i CMake (`brew install cmake` ili <https://cmake.org/download>).

    git clone https://github.com/Kowloyd/ondesmortenot
    cd ondesmortenot
    ./open-in-xcode.command

Skripta preuzima JUCE, pravi `build-xcode/ONDES.xcodeproj` i otvara ga. Prvi put traje nekoliko minuta.

| Šema u Xcode-u | Šta gradi |
|---|---|
| `ONDES_Standalone` | Samostalnu aplikaciju. Najbrži način za rad: Run, i odmah svirate |
| `ONDES_AU` | Audio Unit za Logic i GarageBand |
| `ONDES_VST3` | VST3 |
| `ondes_core_tests` | Testove DSP jezgra |

- Poslije svake izgradnje AU i VST3 se sami kopiraju u `~/Library/Audio/Plug-Ins`.
- Za debagovanje unutar DAW-a: Product > Scheme > Edit Scheme > Run > Executable, pa izaberite DAW.
- Za mjerenje opterećenja i za isporuku koristite Release: Edit Scheme > Run > Build Configuration.
- Fajlove dodajte u `CMakeLists.txt`, pa ponovo pokrenite skriptu. Izmjene samog Xcode projekta se pri tome gube.
- Provjera AU formata: `auval -v aumu Ondx Onda`. Ako Logic ne vidi novu verziju: `killall -9 AudioComponentRegistrar`.
- Paket za isporuku: izgradite Release u `build`, pa `Installer/macos.sh 1.0.0`.

Release je univerzalan (arm64 + x86_64), najstariji podržani sistem je macOS 10.15.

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
