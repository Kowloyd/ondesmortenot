# Tehnička dokumentacija

## Tok signala

    MIDI / MPE / Ribbon / tastatura na ekranu
      -> sekvencer ili arpeđator -> dodjela glasova (8)
         glas:  A + B -> filter -> amplituda -> direktan zvuk
                                          \-> C, modalni rezonator (po glasu)
      -> zajednički rezonator (opciono)
      -> saturacija -> chorus -> delay -> reverb -> stereo -> glavna glasnoća i zaštitni limiter

| Režim | Čuje se |
|---|---|
| Pure | A |
| Harmonic | A + B |
| Resonant | samo C; A i B ga pobuđuju |
| Hybrid | A + B + C |

Prekidači pojedinačnih motora važe u svim režimima. Svi režimi koriste isti glas.

## Moduli jezgra

| Fajl | Uloga |
|---|---|
| `Params.def` | Jedina tabela svih parametara. Odatle nastaju indeksi, JUCE parametri, stanje i presetovi |
| `Dsp.h/.cpp` | Wavetable, anvelope, LFO, sat tempa, zaštita od denormala |
| `Oscillators.h` | Motor A (ograničen spektar, prelivanje između oktavnih tabela) i motor B (24 parcijala, morph, FM) |
| `Resonator.h` | Motor C: 24 modalna rezonatora po glasu, tri modela |
| `Expression.h` | Stanje kanala, Ribbon, tri modela vibrata |
| `Voice`, `Synth` | Glas, dodjela, mono, unison, legato, krađa glasova |
| `Sequencers.h` | Arpeđator i sekvencer sa 16 koraka |
| `Effects.h` | Pet efekata |
| `Engine` | MIDI, MPE, MIDI Learn, raspored događaja, izlaz |
| `FactoryPresets.*` | 200 presetova u čitljivom zapisu |

## Odluke vrijedne pažnje

- **MPE je u jezgru.** Ulaz je `juce::MidiBuffer`, a obrada zona i nota je u jezgru da bi se mogla testirati bez JUCE-a. Testovi koriste poruke koje pravi `juce::MPEMessages`.
- **Rad u realnom vremenu.** Sva memorija se zauzima u `prepare()`. Audio nit ne zauzima memoriju, ne zaključava i ne čita fajlove. Test broji svaku operaciju nad memorijom dok se mijenjaju presetovi. Presetovi se učitavaju na niti interfejsa.
- **MIDI Learn** djeluje odmah u audio niti; vrijednost se kroz red bez zaključavanja vraća hostu i interfejsu.
- **Kontrolni korak** je 16 uzoraka na 48 kHz i raste sa frekvencijom uzorkovanja. MIDI i koraci sekvencera se obrađuju na tačnom uzorku.
- **Povratna sprega** prolazi kroz `tanh`, a rezonator je stabilan za svaku frekvenciju, pa je izlaz uvijek ograničen.
- **Harmonic Morph** i **Spectral Movement** rade nad motorom B, a **Resonance Feedback** nad motorom C.
- **Sekvencer sa okidačem Keys** preuzima tastere, pa arpeđator tada miruje. Sa okidačem Free Run rade zajedno.

## Novi parametar

Dodajte red u `Params.def`, pročitajte ga u jezgru i postavite kontrolu u `Panels.cpp`. Test *Every parameter changes the sound* prijavljuje parametar bez uticaja na zvuk. Identifikatore objavljenih parametara ne mijenjajte.

## Dodavanje preseta

Red u `FactoryPresets.inc`: `@porodica` je polazna tačka, zatim `parametar=vrijednost`, modulacije kao `lfo1>cut:.3` i koraci kao `seq=0,7,-,12`. Poslije izmjene pokrenite kalibraciju glasnoće (`BUILD.md`).
