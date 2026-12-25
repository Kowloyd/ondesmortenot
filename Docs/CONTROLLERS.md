# Podešavanje kontrolera

Postavke sa kartice **Controllers** pripadaju vašem kontroleru. Čuvaju se u projektu, a promjena preseta ih ne dira.

## Expressive E Osmose (MPE)

1. Na Osmose uključite režim za eksterni MPE instrument.
2. U ONDES otvorite **Controllers** i kliknite **Expressive E Osmose**.
3. U hostu dozvolite MPE za traku. Ako se svi tonovi savijaju zajedno, host spaja kanale u jedan.

| Postavka | Vrijednost |
|---|---|
| MIDI Mode | MPE, Lower Zone, glavni kanal 1 |
| Members | 15 (kanali 2 do 16) |
| Note Bend | ±48 polutonova. Mora biti isto kao na uređaju |
| Global Bend | ±2 polutona |

| Gest | Poruka | Djeluje na |
|---|---|---|
| Bočni pokret tastera | Pitch Bend na kanalu note | Visinu samo te note |
| Pritisak | Channel Pressure | Glasnoću te note (**Pressure**) |
| Dublji pritisak | CC 74 | Boju te note (**Timbre**, cilj bira **Timbre moves**) |
| Brzina udara | Velocity | Napad i dinamiku |

Uređaj može sam poslati broj kanala (MCM) i opseg savijanja (RPN 0); ONDES ih prihvata. Ako kontroler ne šalje pritisak, note zvuče punom glasnoćom.
Ribbon u MPE režimu ostaje posebna globalna površina i ne zamjenjuje savijanje pojedinačnih nota.

## Obična MIDI klavijatura

Kliknite **Standard keyboard**. Svi MIDI kanali sviraju isti instrument.

| Kontrola | Poruka | Djeluje na |
|---|---|---|
| Modulacioni točkić | CC 1 | Dubinu vibrata |
| Pedala ekspresije | CC 11 | Glasnoću |
| Aftertouch | Channel ili Poly | Boju, ekspresiju ili oboje |
| Pitch Bend | | Globalnu visinu, ±2 polutona |
| Boja | CC 74 | Boju |
| Pedala | CC 64 | Zadržavanje |

Brojevi kontrolera se mijenjaju na istoj kartici. **Pitch Bend moves ribbon** i **Mod Wheel adds vibrato** prebacuju točkiće na Ribbon.

## MIDI Learn

Desni klik na bilo koju kontrolu, **MIDI Learn**, pa pomjerite kontroler. U tabeli na kartici Controllers svaki kontroler ima svoj opseg (From, To) i krivu odziva.

## Ribbon

- **Bend** pomjera sve note koje držite. **Play** svira sopstveni ton, kao prsten na originalnom instrumentu.
- **Free**, **Semitone** i **Scale** biraju slobodnu ili kvantizovanu visinu.
- **Hold** zadržava položaj kada podignete prst; **Return** određuje brzinu povratka.
