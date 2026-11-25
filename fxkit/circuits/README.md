# fxkit/circuits — efectes fets a partir de l'esquema

Efectes a part, fets a partir del circuit de l'aparell, com el LA-2A (circuit) i el 1176 (circuit) dels llocs de
dinàmica (`core/wingdyn/`). No substitueixen cap model de la WING: són un model més del catàleg de fxkit, just després
del model de la WING del mateix aparell, i en tenen les claus. Així, una memòria de la WING el pot desar com aquell
model.

Són C++ pur (sense JUCE). No reserven memòria al fil d'àudio, i `configure` es pot cridar des d'allà.

| Codi | Nom | Aparell | Claus (les de) | Fitxers |
|---|---|---|---|---|
| `PSA1-C` | PSA-1 (circuit) | Tech 21 SansAmp PSA-1 | RACKAMP, sense CABINET | `Psa1Circuit.h` (el circuit), `Psa1Values.h` (els valors), `psa1/` (el model de Python) |

**Com sonen.**
- Al catàleg de fxkit (`fxkit::catalog()`, `find`) són un `Info` amb `circuit` diferent de 0, i `model` hi apunta al
  model de la WING (per a la pantalla).
- `fxkit::configOf` hi posa el processador propi d'aquell model, només per a la pantalla (el pilot del DRIVE...).
  També hi posa una marca a la taula `real` de `wing::Fx`, que el processador propi no fa servir: `circuitOf`.
- La `fxkit::Unit` veu la marca i fa sonar el circuit.

## PSA-1 (circuit)

**L'esquema.** El va traçar av500 i el va redibuixar DimebuGG (el camí d'àudio analògic). `psa1/sansamp_psa1.py` és
el model del David a partir de l'esquema, i `Psa1Circuit.h` en fa la mateixa traducció a C++.

**Els valors** (`Psa1Values.h`) són els del fitxer de Python tal com són, sense cap ajust amb mesures:
- les zones de l'esquema que no es veien (CRUNCH, DRIVE i la caixa) són l'esbós del traçador;
- els condensadors del BUZZ són estimats;
- el de l'U4b és el "100n?" de l'esquema.

**Com sona.**
- Cada etapa d'amplificador operacional és la seva netlist. Es resol pel mètode DK: els condensadors en trapezoidal
  (bilineal) i l'etapa en espai d'estats.
- Les etapes amb díodes (PRE-AMP, BUZZ i PUNCH, amb zeners de 3,3 V a la realimentació) es resolen amb Newton a cada
  mostra.
- Els TLC2272 (a ±5 V) i els TL072 (a ±15 V) retallen als rails.
- Escala: 1 V de pic = 0 dBFS a l'entrada, i 4 V a la sortida.
- Els controls van al potenciòmetre digital (DS1267) en lineal, a 256 posicions.
- Tot va a 4x a 44,1 i 48 kHz (a 96 kHz, 2x, i a 192 kHz, 1x), com el Python (`ceil (176400 / fs)`).
- **Latència:** 31 mostres a 48 kHz i 63 a 96 kHz. La `Unit` la diu, el mesclador la compensa, i el sec del MIX hi
  va retardat.
- **Temps de càlcul:** ~11 % d'un nucli en estèreo a 48 kHz. És més que els altres efectes.

**Diferències amb el Python.** Cap no canvia el so: la prova hi troba com a molt 0,02 dB i 0,1 punts de THD.
- Els filtres de canvi de freqüència: Kaiser de 128 punts, com el 1176, en lloc dels de `resample_poly`.
- Quan els díodes no condueixen (el corrent faria menys de 0,1 µV), v = p sense Newton.
- El Newton accepta la solució quan cau a la vora de l'interval. El Python passa a bisecció en aquest cas: dona el
  mateix, però amb unes 40 iteracions de més.

**Els controls**, de 0 a 10, amb el 5 a les 12. Les claus són les del RACKAMP:

| Clau | PSA-1 |
|---|---|
| `pre` | PRE-AMP |
| `drive` | DRIVE |
| `buzz` | BUZZ |
| `punch` | PUNCH |
| `crunch` | CRUNCH |
| `heq` | HIGH |
| `leq` | LOW |
| `out` | LEVEL |

**Proves** (`mixer_tests`, "PSA-1 (circuit)"):
- el catàleg i les claus;
- la latència;
- 16 mesures de guany i distorsió en quatre ajustos, contra el Python (`psa1/referencies.py` les torna a treure);
- l'estèreo;
- el MIX amb el retard;
- un insert del canal.

**Comparat amb la PSA-1 de veritat:** no s'hi ha comparat. A M32Emu hi ha mesures de l'AP SansAmp Rack (Audiopunks
amb Tech 21, mode PSA-1), a `FxProbe mesures/AP SansAmp Rack`. Amb els valors de l'esbós, el circuit fa menys guany i
és més fosc que el plugin: a les 12, +0,4 dB amb poc senyal (el plugin, +20,5 dB), i a 4 kHz, -12 dB (el plugin,
+3 dB). La diferència és a les zones tapades de l'esquema.
