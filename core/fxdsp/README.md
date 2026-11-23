# fxdsp - El processat dels efectes de la M32

`FxProcessor` (a `core/FxDsp.h`) és un lloc del rack d'efectes de la M32. La classe té l'estat (filtres, envolupants,
línies de retard, el motor de reverb...), que es comparteix entre tots els tipus i es posa a zero quan canvia el tipus,
i `render()`, que crida el processat del tipus que toca. **El processat de cada efecte és en un fitxer d'aquesta
carpeta.** Per modificar un efecte, n'hi ha prou amb el seu fitxer.

Molts efectes de la WING sonen amb aquests motors: el model de `core/wingfx/` tradueix els seus paràmetres als de la
M32 (vegeu `core/wingfx/README.md`). Els que tenen processador propi (`xxxNative`) no passen per aquí.

## Peces compartides

| Fitxer | Què hi ha |
|---|---|
| `Blocks.h` | Línia de retard, filtre d'un pol, LFO, seguidor d'envolupant, difusor, compressor, veus de modulació i de pitch |
| `ReverbCore.h` | El motor de reverb (FDN): les reverbs, els combinats amb cambra i el Modulation Delay |

## Un fitxer per efecte

| Fitxer | Efecte | Tipus de la M32 | Models de la WING |
|---|---|---|---|
| `delay/Combo.h` | Combinats: Delay + Chamber, Chorus + Chamber, Flanger + Chamber, Delay + Chorus, Delay + Flanger | D/RV, CR/R, FL/R, D/CR, D/FL | cap |
| `delay/Delay.h` | Stereo Delay | DLY | BBD-DL, OILCAN, ST-DL, TAPE-DL |
| `delay/ModDelay.h` | Modulation Delay | MODD | DEL/REV |
| `delay/TapDelay.h` | 3-Tap Delay i 4-Tap Delay | 3TAP, 4TAP | TAP-DL |
| `drive/GuitarAmp.h` | Guitar Amp (estèreo i doble) | AMP, AMP2 | cap |
| `drive/Tube.h` | Tube Stage (estèreo i doble) | DRV, DRV2 | TAPE |
| `dyn/Combinator.h` | Combinator (estèreo i doble) | CMB, CMB2 | cap |
| `dyn/DeEsser.h` | Dual DeEsser i Stereo DeEsser | DES2, DES | DE-S2 |
| `dyn/Fair.h` | Fair Compressor (estèreo, doble i M/S) | FAC, FAC2, FAC1M | cap |
| `dyn/Leisure.h` | Leisure Compressor (estèreo i doble) | LEC, LEC2 | cap |
| `dyn/Limiter.h` | Precision Limiter | LIM | LIMITER |
| `dyn/Ultimo.h` | Ultimo Compressor (estèreo i doble) | ULC, ULC2 | cap |
| `dyn/WaveDesigner.h` | Wave Designer | WAVD | cap |
| `enh/Edison.h` | Edison EX1 | EDI | cap |
| `enh/Enhancer.h` | Enhancer (estèreo i doble) | ENH, ENH2 | ENHANCE |
| `enh/Exciter.h` | Exciter (estèreo i doble) | EXC, EXC2 | EXCITER |
| `enh/Imager.h` | Stereo Imager | IMG | V-IMG |
| `enh/SoundMaxer.h` | Sound Maxer | SON | cap |
| `eq/GraphicEq.h` | GEQ i TrueEQ (estèreo i dobles) | GEQ2, GEQ, TEQ2, TEQ | GEQ |
| `eq/MidEq.h` | Xtec EQ5 (Pultec MEQ-5), estèreo i doble | PQ5, PQ5S | cap |
| `eq/Pultec.h` | Xtec EQ1 (Pultec EQP-1A), estèreo i doble | P1A, P1A2 | cap |
| `mod/ChorusFlanger.h` | Stereo Chorus i Stereo Flanger | CRS, FLNG | CHORUS, FLANGER |
| `mod/Dimension.h` | Dimensional Chorus | DIMC | DIMCRS |
| `mod/MoodFilter.h` | Mood Filter | FILT | MOOD |
| `mod/Phaser.h` | Stereo Phaser | PHAS | PHASER |
| `mod/Rotary.h` | Rotary Speaker | ROTA | ROTARY |
| `mod/SubOctaver.h` | Sub Octaver | SUB | P-BASS, SUB, SUB-M |
| `mod/Tremolo.h` | Tremolo / Panner | PAN | PANNER |
| `pitch/Pitch.h` | Stereo Pitch i Dual Pitch | PIT, PIT2 | DOUBLE, PITCH |
| `reverb/GatedReverse.h` | Gated Reverb i Reverse Reverb | GATE, RVRS | GATED, REVERSE |
| `reverb/Reverb.h` | Reverbs: Hall, Ambience, Rich Plate, Room, Chamber, Plate, Vintage Reverb, Vintage Room | HALL, AMBI, RPLT, ROOM, CHAM, PLAT, VREV, VRM | AMBI, BPLATE, CHAMBER, CONCERT, HALL, PLATE, ROOM, SHIMMER, SPRING, V-PLATE, V-REV, V-ROOM, VSS3 |

Alguns fan servir funcions d'un altre fitxer: els combinats (`delay/Combo.h`) criden `delayCommon()` (`delay/Delay.h`) i
`chorusFlanger()` (`mod/ChorusFlanger.h`).

## Afegir o canviar un efecte

- **Canviar com sona:** el fitxer de l'efecte. Si cal estat nou (un filtre, una envolupant...), es declara a la classe, a
  `FxDsp.h`, i es posa a zero a `resetState()`.
- **Un efecte nou:** el tipus i els paràmetres a `FxDefs.h`; la funció, declarada a la classe (a la llista "El processat de
  cada efecte"), amb el seu fitxer aquí i l'`#include` al final de `FxDsp.h`; i el `case` a `render()`.
- Cada fitxer inclou `FxDsp.h`, perquè l'editor el pugui obrir sol.
