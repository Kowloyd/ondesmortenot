# ONDES

Hibridni ekspresivni elektronski instrument u duhu istorijskog Ondes Martenota. C++20, JUCE 8, CMake.
Isti izvorni kod gradi VST3, AU i samostalnu aplikaciju za macOS (Apple Silicon i Intel), Windows x64 i Linux x64.

![ONDES interfejs](Docs/interface.png)

## Preuzimanje i instaliranje

Svaka izmjena koda automatski gradi, testira i pakuje sve tri platforme.

1. Prijavite se na GitHub i otvorite karticu **Actions**, pa posljednji zeleni posao *Build ONDES*.
2. Na dnu stranice, pod **Artifacts**, preuzmite paket za svoj sistem i raspakujte ga.

| Sistem | Paket | Instalira |
|---|---|---|
| Windows x64 | `ONDES-1.0.0-Windows-x64-Setup.exe` | VST3 i samostalnu aplikaciju |
| macOS (Apple Silicon i Intel) | `ONDES-1.0.0-macOS.pkg` | VST3, AU i samostalnu aplikaciju |
| Linux x64 | `ONDES-1.0.0-Linux-x64.tar.gz` | VST3 folder kopirajte u `~/.vst3` |

Paketi još nisu potpisani, pa sistem upozorava pri prvom pokretanju:

- **Windows:** *More info*, pa *Run anyway*.
- **macOS:** pokušajte otvoriti `.pkg`, zatim System Settings > Privacy & Security > *Open Anyway*.

Poslije instalacije u DAW-u pokrenite ponovno skeniranje pluginova.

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
| `Installer` | Instaleri za Windows i macOS |
| `Docs` | `BUILD.md`, `CONTROLLERS.md` (Osmose i obična klavijatura), `TECHNICAL.md` |

## Prije komercijalnog objavljivanja

- **JUCE licenca.** JUCE je dostupan pod AGPLv3 ili pod komercijalnom licencom. Zatvoren komercijalni proizvod traži komercijalnu: <https://juce.com/get-juce>.
- **Oznaka proizvođača.** `ONDES_COMPANY`, `ONDES_MANUFACTURER_CODE` i `BUNDLE_ID` u `CMakeLists.txt` su privremene vrijednosti. Promijenite ih prije prve objave i poslije ih ne dirajte, jer hostovi po njima prepoznaju plugin.
- **Potpisivanje.** macOS paket traži Developer ID potpis i notarizaciju (`Installer/macos.sh` prima `APP_IDENTITY` i `INSTALLER_IDENTITY`), a Windows instaler sertifikat. To se radi vašim nalogom.
- Fontovi Fira Sans i Crimson Text su pod SIL OFL licencom (`Assets/OFL-*.txt`).
