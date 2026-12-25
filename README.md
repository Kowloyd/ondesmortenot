# ONDES

Hibridni ekspresivni elektronski instrument u duhu istorijskog Ondes Martenota. C++20, JUCE 8, CMake.
Isti izvorni kod gradi VST3, AU i samostalnu aplikaciju za macOS (Apple Silicon i Intel), Windows x64 i Linux x64.

## Najbrži put do gotovog plugina, bez instaliranja alata

1. Napravite prazan GitHub repozitorijum i postavite u njega sadržaj ovog foldera, uključujući `.github`.
2. Otvorite karticu **Actions**. Posao *Build ONDES* gradi i testira sve tri platforme.
3. Kada završi, preuzmite `ONDES-macOS-universal`, `ONDES-Windows-x64` ili `ONDES-Linux-x64`.

## Izgradnja na sopstvenom računaru

Potrebni su CMake 3.22+, Git i C++20 kompajler. JUCE 8.0.15 se preuzima sam. Detalji: `Docs/BUILD.md`.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure

Rezultat je u `build/ONDES_artefacts/Release`: `VST3/ONDES.vst3`, `AU/ONDES.component` (macOS) i `Standalone/ONDES`.

## Sadržaj

| Folder | Šta je unutra |
|---|---|
| `Source/Core` | DSP, glasovi, MIDI/MPE, Ribbon, efekti, presetovi. Čist C++20, bez JUCE-a i bez koda vezanog za platformu |
| `Source/Plugin` | JUCE sloj: procesor, biblioteka presetova, grafički interfejs |
| `Tests` | Testovi jezgra, testovi plugina, kalibracija glasnoće presetova |
| `Docs` | `BUILD.md`, `CONTROLLERS.md` (Osmose i obična klavijatura), `TECHNICAL.md` |

## Prije komercijalnog objavljivanja

- **JUCE licenca.** JUCE je dostupan pod AGPLv3 ili pod komercijalnom licencom. Zatvoren komercijalni proizvod traži komercijalnu: <https://juce.com/get-juce>.
- **Oznaka proizvođača.** `ONDES_COMPANY`, `ONDES_MANUFACTURER_CODE` i `BUNDLE_ID` u `CMakeLists.txt` su privremene vrijednosti. Promijenite ih prije prve objave i poslije ih ne dirajte, jer hostovi po njima prepoznaju plugin.
- **Potpisivanje.** macOS paketi traže Developer ID potpis i notarizaciju, Windows instaler sertifikat. To se radi vašim nalogom.
- Fontovi Fira Sans i Crimson Text su pod SIL OFL licencom (`Assets/OFL-*.txt`).
