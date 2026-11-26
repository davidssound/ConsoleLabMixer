# fxkit/circuits — efectes fets a partir de l'esquema

Efectes a part, fets a partir del circuit de l'aparell, com el LA-2A (circuit) i el 1176 (circuit) dels llocs de
dinàmica (`core/wingdyn/`). No substitueixen cap model de la WING: són un model més del catàleg de fxkit, just després
del model de la WING del mateix aparell, i en tenen les claus. Així, una memòria de la WING el pot desar com aquell
model.

Són C++ pur (sense JUCE). No reserven memòria al fil d'àudio, i `configure` es pot cridar des d'allà.

| Codi | Nom | Aparell | Claus (les de) | Fitxers |
|---|---|---|---|---|
| `PSA1-C` | PSA-1 (circuit) | Tech 21 SansAmp PSA-1 | RACKAMP, sense CABINET | `Psa1Circuit.h` (el circuit), `Psa1Values.h` (els valors de l'esquema), `psa1/` (el model de Python) |
| `LA2A-C` | LA-2A (circuit) | Teletronix LA-2A | LA Leveler, sense MIX | el del lloc de dinàmica (`core/wingdyn/`), com a insert |
| `1176-C` | 1176 (circuit) | UREI 1176LN Rev D | 76 Limiter Amp, sense MIX | el del lloc de dinàmica (`core/wingdyn/`), com a insert |
| `SPLTD-C` | Transient Designer (circuit) | SPL Transient Designer | Wave Designer, sense MIX | el del lloc de dinàmica (`fxkit/dyn/`), com a insert |

A més, el **RACKAMP** (el model de la WING) sona amb el mateix circuit de la PSA-1, però amb els valors ajustats a
l'AP SansAmp Rack (`RackAmpValues.h`, `rackamp/`): vegeu més avall.

**Els circuits de dinàmica com a efectes.** El LA-2A, el 1176 i el Transient Designer (circuit) són els dels llocs
GATE i COMP del canal, i també es poden posar com a efectes en un insert:
- al catàleg, al final de la família DYN;
- les claus són les del lloc de dinàmica, menys "mix" (el MIX és el de l'efecte, `fxmix`);
- la pantalla és la de dinàmica (el model `LIMITER`, Precision Limiter, només per a la família): la corba queda plana i
  la barra de reducció és la del circuit;
- el LA-2A i el 1176 sonen amb el `NativeChain`, amb la mateixa conversió que al lloc de dinàmica
  (`wing::circuitLibrary`, `make`). El 1176 té la latència del seu sobremostreig (31 mostres a 48 kHz), i la `Unit` la
  diu i retarda el sec del MIX;
- el Transient Designer sona amb `fxkit::dyn::Unit`.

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

**Comparat amb el plugin de Tech 21:** amb els valors de l'esbós, el circuit fa menys guany i és més fosc que l'AP
SansAmp Rack: a les 12, +0,4 dB amb poc senyal (el plugin, +20,5 dB), i a 4 kHz, -12 dB (el plugin, +3 dB). La
diferència és a les zones tapades de l'esquema. El RACKAMP és aquest mateix circuit ajustat al plugin.

## RACKAMP (la PSA-1 ajustada a l'AP SansAmp Rack)

El RACKAMP de la WING és una SansAmp PSA-1, amb els mateixos controls. Ara sona com l'AP SansAmp Rack (Audiopunks amb
Tech 21, mode PSA-1). És el mateix circuit (`Psa1Circuit.h`), però amb els valors de `psa1::rackAmp()`
(`RackAmpValues.h`, generat), i amb el CABINET: apagat, les dues etapes de caixa passen sense filtrar. Del GTR Modern de
`core/wingfx/amp/RackAmp.h` només en queda la pantalla (el processador propi del nucli, que `configOf` hi posa per
dibuixar-la).

**Els valors ajustats.**
- Els valors de les zones de l'esquema que no es veien (CRUNCH, DRIVE, la caixa, els condensadors del BUZZ i el de
  l'U4b).
- Amb més fre, els de l'esquema del LOW / HIGH i del PUNCH.
- La corba de cada control (la del PUNCH, una taula: al plugin, entre 0 i 1 no fa res).
- Les escales d'entrada (1,54 V) i de sortida (7,16 V).
- El guany de la caixa (0,2), perquè després del DRIVE no retalli res més, com el plugin.

Cada valor diu quantes vegades el de l'esquema. Alguns de l'esbós arriben a ×10, i dos del LOW (que l'esquema sí que
dona) canvien força (×0,1 i ×7,8). Pot ser que el plugin no sigui idèntic a l'aparell, o que el traçat no sigui exacte
allà.

**L'error que queda** (a la capçalera de `RackAmpValues.h`):
- a les 12: +20,2 dB amb poc senyal (el plugin, +20,5); a -18 dBFS, -2,2 dB i 55 % de THD (el plugin, -1,9 dB i 58 %);
- net: la corba a 1 kHz, a 0,2-0,3 dB;
- resposta neta, de 30 Hz a 4 kHz: menys de 0,7 dB; als aguts extrems, uns quants dB (fins a 10 dB a 16 kHz amb el
  HIGH als extrems);
- el retall amb el DRIVE al màxim, com el plugin (-41,8 dBFS contra -41,6); amb el PUNCH al màxim, 3-4 dB.

**Les dades** són les mesures de fxprobe de M32Emu, a `FxProbe mesures/AP SansAmp Rack`: les carpetes de les 18:2x
(ajust de fàbrica) i `2026-11-25_a_les_12`.

**Per tornar-ho a fer** (numpy i scipy, uns 20-30 minuts):

```
cd fxkit/circuits/rackamp
python3 fit.py 150        # l'ajust en petit senyal (fit.json; comença del que hi ha; --de-nou: de l'esquema)
python3 nl.py 0.2         # les escales d'entrada i sortida, amb el guany de la caixa 0,2 (volts.json)
python3 informe.py        # l'error que queda (err.json)
python3 genrack.py        # escriu ../RackAmpValues.h
```

`PSA1_MESURES=carpeta` canvia d'on es llegeixen les mesures. Per defecte, és la carpeta de M32Emu al costat del
mesclador.
