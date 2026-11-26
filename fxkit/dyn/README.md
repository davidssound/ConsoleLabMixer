# fxkit/dyn — models dels llocs GATE i COMP que fa sonar fxkit

Models de dinàmica dels canals (els llocs GATE i COMP) que el `NativeChain` del nucli no fa sonar. És compartit amb
M32Emu, com la resta de fxkit. No toca el nucli: els models de la WING continuen a `core/wingdyn/`.

| Codi | Nom | Què és | Fitxers |
|---|---|---|---|
| `WAVE` | Wave Designer | el model de la WING (el nucli el té, sense so): un modelador de transitoris, calibrat amb el Waves Smack Attack | `WaveDesigner.h`, `wave/` (mesures i ajust) |
| `SPLTD-C` | Transient Designer (circuit) | l'SPL Transient Designer de l'esquema, amb les claus del Wave Designer (com el LA-2A (circuit) té les del LA Leveler) | `SplTdCircuit.h`, `spltd/` (l'original del David) |

`DynKit.h` és el que fa servir l'amfitrió:
- `circuits()` i `findCircuit()`: els models nous, com `wing::circuitLibrary`;
- `kindOf (codi)`: si el model el fa sonar fxkit;
- `cfgOf (json del lloc)`: la configuració;
- `Unit`: un per lloc. Fa `configure` (sense memòria nova) i `process (L, R, n)` en el lloc, i dona `grDb` per al
  mesurador.

Les claus són les del WAVE:

| Clau | Control |
|---|---|
| `att` | ATTACK, de -100 a 100 |
| `sust` | SUSTAIN, de -100 a 100 |
| `g` | OUT GAIN (dB) |
| `mix` | MIX (%) |
| `gain` | GAIN (dB) |

Al mesclador: `mixer::findDyn`, `Model::slotCfg` (`DynSlotCfg::kit`), `MixerEngine` (`gateK` i `dynK`) i el
desplegable de la pàgina CANAL (secció "Circuits (Console Lab)").

## Wave Designer (WAVE)

**El que fa.** Es comporta com el Waves Smack Attack:
- **ATTACK:** en començar un so, el guany puja (ATTACK > 0) o baixa (< 0).
  - El valor és el sostre: ±23 dB al 100 %, ±11,5 dB al 50 %.
  - La corba en el temps és sempre la mateixa: la diferència (dB) entre una envolupant ràpida i una de lenta, que
    puja en 15,5 ms.
  - Quan baixa, la diferència va multiplicada per 4, i per això es queda al sostre uns 10 ms abans de tornar.
  - No depèn del nivell.
  - Amb un so estable queda un petit guany fix: +1,5 dB amb l'ATTACK positiu, -0,6 dB amb el negatiu.
- **SUSTAIN:** mentre un so s'apaga, el guany puja o baixa en proporció a quant ha caigut l'envolupant respecte a una
  memòria del pic que baixa en 1,1 s. Al +100 recupera 0,7 dB per cada dB que cau, i el -100 n'hi treu 1,17. Amb un so
  estable no fa res.
- És estèreo enllaçat: el detector és el canal més alt.

**Com s'ha calibrat** (`wave/`).
1. `senyal.py` fa el senyal de prova (`prova.wav`): ràfegues d'1 kHz a -30, -18 i -6 dBFS, i cops de 150 Hz que
   s'apaguen (tau 60 ms) a -12 i -24 dBFS.
2. `"Console Lab Mixer" --render "Smack Attack Mono" prova.wav sa_a100_s0.wav "Attack=100" "Sustain=0"` el fa passar
   pel plugin (8 ajustos: ATTACK -100, -50, 50 i 100, i SUSTAIN -100, -50, 50 i 100). La resta de controls es deixen
   als valors per defecte.
3. `envol.py` en treu el guany en el temps (envolupant de Hilbert): a les ràfegues, de 0,5 a 400 ms; als cops, de 1 a
   250 ms.
4. `fitwave.py` ajusta els valors de `WaveDesignerParams`, amb el mateix codi C++ (`wavelib.cpp`, per a ctypes).

Les gravacions són a M32Emu: `FxProbe mesures/Smack Attack Mono/renders_2026-11-25`. Les mesures de fxprobe de la
mateixa carpeta (tons fixos i les mètriques de compressor) no serveixen per a un modelador de transitoris.

**L'error que queda:** 0,84 dB de mitjana.
- ATTACK +100 (ràfega a -18 dBFS): +24 / +21 / +15 / +10 / +7 / +3,5 dB als 0,5 / 1 / 2 / 5 / 8 / 20 ms. El Smack
  Attack fa +24 / +22 / +17 / +10 / +7,5 / +3,5.
- ATTACK negatiu: torna una mica més tard (-4,5 dB als 35 ms; el Smack, -2,3).
- SUSTAIN als cops: entre 1 i 3 dB de diferència. La cua amb +100 a 250 ms fa +24 dB (el Smack, +27).
- Al principi dels cops fluixos, el model fa uns dB més que el Smack, que té una sensibilitat pròpia.

**El que no fa:** els altres controls del Smack Attack (sensibilitat, durada i forma de l'atac i del sustain, i
GUARD). La WING tampoc no els té.

## Transient Designer (circuit) (SPLTD-C)

`SplTdCircuit.h` és `spltd/spl_transient_designer.cpp`, del David, tal com és. La prova "Transient Designer
(circuit)" de `mixer_tests` compila l'original i comprova que surt igual mostra a mostra.

La cadena, de l'esquema:
- la cadena lateral amb un passa-alts de 80 Hz i un rectificador de precisió;
- l'ATTACK: dues envolupants i la seva diferència (IC3C), suavitzada;
- el SUSTAIN: dues envolupants (1,7 s i 5 ms) i la seva diferència (IC3A);
- els potenciòmetres bipolars, el sumador de la tensió de control;
- el VCA THAT 2181 (7,36 dB/V);
- els rails dels TL07x.

0 dBFS = +18 dBu = 8,7 V de pic. Un per canal, com l'aparell.

**Com sona.** Amb l'ATTACK a +100 i una ràfega a -18 dBFS: +1,2 / +5,3 / +8,4 / +4,1 dB als 3 / 10 / 35 / 100 ms. A
-6 dBFS fa més (+13,5 dB als 35 ms) i a -30 dBFS gairebé res (+0,3 dB). És a dir, depèn del nivell i és més lent que
el Wave Designer. És el que fa el fitxer: no s'ha ajustat amb cap mesura.
