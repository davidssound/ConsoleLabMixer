# Efectes de la WING: un fitxer per model

Cada model del rack de la WING (63, els de WING Edit 1.3) és en un fitxer propi, per famílies:

Al fitxer del model hi ha els paràmetres i, si en té, el processador propi (`xxxNative`). Alguns models tenen, a més,
paràmetres **extra** (`withExtra`, `FxModel::extra`): els que la WING té a la memòria però que el model no declara (no
surten a la pàgina ni van al motor). Hi són perquè la llista sigui completa (`core/FxCatalog.h`, vincles de FxProbe).
Els que el processador propi llegeix directament porten `direct (...)`; els que no tenen rang conegut, `X (...)`. Una
prova (m32_core_tests) comprova que cada clau de les memòries reals és al catàleg. Ara en tenen: VSS3 (les capes ER, TAIL
i MOD), els cinc channel strips (amb els rangs dels models que els formen), DEQ3, SPKMAN, PCORR (les tecles), EXT, GEQ
(les 31 bandes), E88, F110, ENHANCE, MACH4 i PULSAR. Els models que sonen amb un
motor de la M32 (el que diu `m32::FX_...` a `model (...)`) tenen el processat a `core/fxdsp/`, també un fitxer per
efecte: la taula de `core/fxdsp/README.md` diu quin fa servir cada model.


| carpeta    | models |
|------------|--------|
| `reverb/`  | HALL, ROOM, CHAMBER, PLATE, CONCERT, AMBI, VSS3, V-ROOM, V-REV, V-PLATE, BPLATE, GATED, REVERSE, DEL/REV, SHIMMER, SPRING (`ReverbBase.h`: els 8 paràmetres que comparteixen les 5 primeres) |
| `delay/`   | ST-DL, TAP-DL, TAPE-DL, OILCAN, BBD-DL |
| `mod/`     | DIMCRS, CHORUS, FLANGER, ROTARY, PHASER, PANNER, MOOD, V-IMG |
| `pitch/`   | PITCH, DOUBLE, PCORR |
| `exciter/` | EXCITER, ENHANCE, TAPE |
| `sub/`     | P-BASS, SUB, SUB-M |
| `amp/`     | RACKAMP, UKROCK, ANGEL (fa servir els paràmetres de l'UKROCK), JAZZC, DELUXE, BODY (`AmpCore.h`: el que comparteixen els cinc amplificadors) |
| `eq/`      | GEQ, PIA, PULSAR, SOUL, E88, E84, F110, MACH4, DEQ3 |
| `dyn/`     | C5-CMB, LIMITER, DE-S2 |
| `strip/`   | \*EVEN\* (EQ de l'E88), \*SOUL\* (EQ de la SOUL), \*VINTAGE\*, \*BUS\* (EQ de l'E84), \*MASTER\* (EQ de la MACH4) |
| `other/`   | SPKMAN, EXT |

`fx_compare --list` diu el fitxer de cada model, i `fx_compare --params CODI` també. Les mesures de fx_compare ho
escriuen a la primera línia de `summary.txt` i d'`explore.txt`.

## Què hi ha en un fitxer

- A dalt, el codi, el nom, l'apartat del manual i **quin motor el fa sonar**.
- La funció que fa el model (`hall()`, `vintage()`...), amb **els paràmetres**: un per línia, com surten a la pàgina
  d'efectes. Hi ha tres menes:
  - `P (clau, nom, mínim, màxim, per defecte, log, unitats, motor [, escala, desplaçament, conversió])`: continu.
  - `E (clau, nom, "A|B|C", opció per defecte, motor)`: menú.
  - `B (clau, nom, per defecte, motor)`: interruptor.
- El "motor" diu a quin paràmetre del motor de la M32 va (`"Decay"`; `"Feed Left|Feed Right"` = a tots dos; `"@out"`
  = guany de sortida de l'efecte; `none` = encara no s'emula). El valor es converteix com `motor = valor × escala +
  desplaçament`, o amb `CV_DB2PCT` (dB -> %).
- A la llista final (`fixed`), paràmetres del motor amb un valor fix.
- Si el model fa servir el **processador propi** (EQ i channel strips, SPKMAN, DEQ3, BODY, els amplificadors), la
  funció `...Native()` passa els valors de la memòria als blocs del processador (filtres, gate, bandes d'EQ, bandes
  dinàmiques, dos compressors en sèrie, limitador, guany i, al principi, l'amplificador): és on es retoca com sona. `r.num ("clau", per defecte)`,
  `r.flag (...)` i `r.text (...)` llegeixen la memòria; `addBand (n, kPEQ, freqüència, guany, Q)` afegeix una banda.
- GEQ i C5-CMB tenen una conversió pròpia (`...Convert()`).
- Els **amplificadors** (RACKAMP, UKROCK, ANGEL, JAZZC, DELUXE) tenen una etapa pròpia (`NativeCfg::amp`): filtres
  abans de saturar, compressió ("sag"), saturació (de tanh a retall dur, amb asimetria), la veu de després, la caixa i
  els controls de to. Cada model en porta la "veu" mesurada (`AmpVoice`: les bandes, el guany fins a saturar i després
  per a DRIVE 5 i per pas, la forma); `AmpCore.h` hi posa els controls de to i el SAG (`ampSetup`, `ampBass`...).

## Per ajustar un efecte amb una mesura

1. Mesura l'original (la WING de veritat o un plugin) amb **fxprobe**: amb un ajust concret, o explorant-ne els
   paràmetres (millor en cua, per deixar-lo treballant).
2. Mesura la nostra emulació amb el mateix ajust: `fx_compare --model CODI --set clau=valor ... --out carpeta
   --against carpeta_de_l_original` (o `--explore`).
3. Passa'm les dues carpetes i el codi del model (o el fitxer de `core/wingfx/` que surt a la mesura): el canvi va en
   aquell fitxer i no toca els altres efectes.

## Per afegir un model

Copia un fitxer semblant, canvia'n el codi, el nom i els paràmetres, inclou-lo a `All.h` i posa'l a la llista (en
l'ordre on ha de sortir a la pàgina d'efectes).

## Mesures rebudes i què se n'ha fet

`tools/fxmatch/compare_explore.py` posa al costat l'exploració d'un plugin i la de la nostra emulació:

```
fx_compare --model "*VINTAGE*" --set d_on=1 --explore 11 --explore-no-impulse --explore-only d_in,d_out --out nostra
python3 tools/fxmatch/compare_explore.py plugin/explore.csv nostra/explore.csv "Input=d_in" "Output=d_out"
```

Per a una tanda sencera (la carpeta que fa fxprobe, amb una carpeta per plugin):

```
python3 tools/fxmatch/tanda.py "FxProbe mesures" --fer-nostra /tmp/nostra --out informe.txt
```

Per a cada plugin diu de quin model de la WING és la referència i quins controls s'hi corresponen (la taula `REF` de
`tanda.py`: afegeix-hi els plugins nous), com s'ha preparat la mesura, els avisos (porta tancada, amplificador
saturat, reverb o vibrato engegats, modulació massa lenta o no periòdica, senyal mono en un imager), les dades per
ajustar i, amb `--fer-nostra`, la nostra versió mesurada amb fx_compare al costat. Per mena d'efecte, també sols:

| Script | Per a | Què en treu |
|---|---|---|
| `modfit.py` | chorus, vibrato, rotary, doubler, flanger | velocitat, retard i AM de pic a pic, desfasament L/R, nivell del so modulat respecte al directe, desafinació que fa el batec (`--batec`), llei velocitat-control (`--llei`: recta, exponencial i taula per a `lerpTable`) |
| `ampfit.py` | amplificadors, saturació, cinta | guany amb poc senyal, on comença a saturar, sortida màxima, THD a -30/-18/0 dBFS, harmònics parells o senars; amb `--to`, què fa cada control de to per octaves |
| `stereofit.py` | imagers, panoramització | L, R, posició (com un pan d'igual potència), potència total, si la diferència L/R depèn de la freqüència |

Tots tres accepten `"Control=clau" --nostra nostra/explore.csv` per posar-hi la nostra al costat (per la posició del
control) i marquen amb `?` el que no passa del triple de la variació entre dues mesures iguals.

Per als amplificadors, amb mesures soltes (sense exploració; una subcarpeta per model de la WING, com
`FxProbe mesures/GTR Amp Mono/UKROCK/`, amb les mesures sense caixa a DRIVE 1 i 5 i amb caixa a DRIVE 1):

```
python3 tools/fxmatch/ampcmp.py "FxProbe mesures/GTR Amp Mono"            el plugin i la nostra, mesura per mesura
python3 tools/fxmatch/ampvoice.py "FxProbe mesures/GTR Amp Mono" UKROCK   la "veu" del model per a C++ (numpy, scipy)
```

`ampcmp.py` mesura la nostra amb els mateixos ajustos (guany a 1 kHz i THD a -30/-18/-6 dBFS, diferència de resposta
per terços d'octava, corba estàtica). `ampvoice.py` reparteix els filtres entre abans i després de saturar (amb molta
saturació, la resposta és la del filtre de després; on el senyal no arriba a retallar, es veu el d'abans), els ajusta
amb bandes RBJ, treu la caixa, i ajusta la saturació a la corba estàtica (guany i THD) per a cada DRIVE. Escriu el
bloc `AmpVoice` del model. (A C++, la caixa de cada model es va ajustar amb una disposició de bandes pròpia; la de
l'script és la mateixa per a totes.)

| Plugin (fxprobe) | Model de la WING | Estat |
|---|---|---|
| UADx 1176LN Rev E | \*VINTAGE\* (1176) | Ajustat: guany i llindar per a cada INPUT, OUTPUT, relació i colze per a cada RATIO, atac i alliberament (63 %). Falta: la cua lenta de l'alliberament ràpid, l'atac més ràpid com més INPUT, la distorsió (2n harmònic) |
| UADx LA-2A Gray | \*VINTAGE\* (LA-2A) | Ajustat: llindar, relació i colze per a cada PEAK RED., guany per a cada GAIN, mode LIMIT, alliberament en dues etapes. Falta: la saturació de sortida amb molt de GAIN |
| UADx LA-2 | — | Per comparar (és un altre model) |
| UADx Pultec EQP-1A | PULSAR, \*VINTAGE\* (EQ1) | Ajustat: les quatre corbes a 30 Hz, 8 kHz i 10 kHz. Falta mesurar: HI WIDTH (HF Q) amb HF BOOST a 5, LOW FREQ, HIGH FREQ i HF ATTEN FREQ amb el seu BOOST/ATTEN a 5, i BOOST i ATTEN alhora |
| UADx EMT 250 | V-REV | Comparat: s'hi acosta (EDT igual). Cal tornar-lo a mesurar amb **Noise = Off** (el soroll falseja el T30) |
| UADx EMT 140 | V-PLATE | Comparat: s'hi acosta a l'ajust de partida; l'EMT 140 té un mínim d'1,2 s i els aguts no passen d'1,8 s |
| UADx Studer A800 | TAPE | Bones dades (saturació, "head bump", velocitats): falta un bloc de saturació de cinta al processador propi (l'etapa d'amplificador, `NativeCfg::amp`, ja en pot fer la base) |
| UADx Galaxy Tape Echo | TAPE-DL | Cal tornar-lo a mesurar amb **Wet Solo = On**, un **Echo Rate** de veritat (p. ex. 300 ms) i Loop Age = New |
| UADx Lexicon 224 | HALL | Ajustat (vegeu la cinquena tanda) |
| UADx Studio D, Brigade, Waterfall | DIMCRS, CHORUS, ROTARY | Les proves de to no serveixen per a la modulació: cal una prova nova (velocitat i profunditat) |
| UADx Dream 65 | DELUXE | Només la mesura (sense exploració) |
| Waves SuperTap | (TAP-DL) | No és el model de la WING (Korg SDD-3000) |
| UADx Topline Vocal Tune | PCORR | PCORR encara no s'emula |
| **Segona tanda (mesurada amb la versió anterior de fxprobe):** | | |
| UADx SSL E Channel Strip | SOUL, \*SOUL\* | Cal tornar-lo a mesurar: l'EQ (EQ In), el compressor (COMP In) i el gate (EXP In) estaven apagats |
| Aphex Vintage Aural Exciter | EXCITER | Els controls no són els de la WING (AX Mix i Mode): serveix per a la forma del filtre i els harmònics |
| UADx Dream 65 / Lion 68 | DELUXE / UKROCK | Ara els amplificadors van amb el processador propi, calibrats amb el GTR (vegeu la quarta tanda) |
| Waves Submarine, MaxxBass | SUB, P-BASS | Tornar-los a mesurar amb la prova de modulació (subgreus); MaxxBass amb Harmonics gain pujat |
| Waves SoundShifter | PITCH | Tornar-lo a mesurar amb la prova de modulació (to de sortida) |
| Waves Brauer Motion, MetaFilter, H-Delay | PANNER, MOOD, BBD-DL | Tornar-los a mesurar amb la prova de modulació |
| Waves S1 Imager | V-IMG | Per estudiar |
| Waves dbx-160 | (dinàmica de canal) | No és al rack d'efectes de la WING |
| **Tercera tanda (fxprobe amb la preparació, 21-11-2026):** | | |
| UADx SSL E Channel Strip | SOUL 9000 (dinàmica de canal) | Ajustat: la corba del compressor (colze que s'estreny amb la relació, relació efectiva, centre del colze) i l'atac (30 ms; FAST 3 ms). La porta/expansor ja s'hi assemblava (expansor 2:1, atac 0,5 ms). La mesura de la porta era amb el llindar massa alt (calibratge antic; ja corregit) |
| UADx SSL G Bus Compressor | SOUL Bus Comp (dinàmica de canal) | Ajustat: RELEASE (el temps al 63 % és ~1/3 del valor) i AUTO (1,0/2,1 s contra 1,2/2,3 s). Colze i relació ja hi eren |
| UADx Pultec EQP-1A | PULSAR, \*VINTAGE\* | Ajustat: HI WIDTH (era al revés: la taula és l'amplada mínima). LOW FREQ, HIGH FREQ i ATTEN FREQ dins d'1 dB (l'UAD té +1,1 dB de guany fix) |
| UADx Pultec MEQ-5, Waves PuigTec MEQ5 | PULSAR (EQ5) | Nou: la secció EQ5 sona (guany i Q per a cada posició dels tres controls, error < 0,25 dB). Les freqüències dels menús, comprovades; MID DIP més estret i menys fons als aguts, HI PEAK més estret com més amunt |
| Waves Scheps 73 | E84 | Ajustat: les formes de Neve (prestatge de greus ressonant a 2,4x, d'aguts molt ample, campana de mitjos Q 0,4); dins d'1 dB, menys el realç d'aguts gran (fins a 2 dB a 500 Hz) |
| Waves API-560 (estèreo i mono) | PIA | Refet amb el processador propi: 10 campanes d'una octava amb Q proporcional (0,25 fins a 3 dB, 0,6 a 12 dB), com l'API; abans era el GEQ de terç d'octava de la M32. (El Waves fa menys guany que el que diu el control, fora dels extrems: aquí el valor és el guany al centre) |
| UADx SSL E Channel Strip (2a vegada) | SOUL, \*SOUL\* | Ajustats els prestatges (greus a 1,2x i Q 0,45; aguts molt amples, a 0,28x i Q 0,5). Els mitjos no: amb les mesures per octaves, el guany i la Q d'una campana estreta no es poden separar |
| UADx 1176LN Rev E | 76 Limiter Amp, \*VINTAGE\* | Comparat amb INPUT al màxim (24 dB de reducció): corba dins d'1 dB, alliberament al 90 % dins del 10 %. Ajustat: l'atac depèn de l'INPUT (a 0 dB, ~1 ms a totes les posicions) |
| UADx LA-2A Tube | LA Leveler, \*VINTAGE\* | Temps d'atac i alliberament iguals. El llindar i el guany són els del LA-2A Gray (aquest Tube comprimeix 5-7 dB més tard): no s'ha tocat |
| UADx EMT 250 | V-REV | L'EDT segons TIME, igual (2,4 s contra 2,2 a 2,8 s). Mesurat amb Noise = On (ara fxprobe l'apaga) |
| UADx Lexicon 224, Pure Plate, Magma Springs | V-ROOM, PLATE, SPRING | El T30 segueix DECAY com als plugins: res a canviar |
| UADx Studio D | DIMCRS | Ajustat: velocitat 0,27 Hz (modes 1 i 2) i 0,56 Hz (3 i 4), i la mateixa profunditat als quatre modes (abans el mode 1 gairebé no modulava). Afecta també el Dimension-C de la M32 |
| UADx Galaxy, H-Delay | TAPE-DL, BBD-DL | Sense dades útils: Echo Rate a 0 ms / Sync a Host. Ara fxprobe ho prepara sol |
| **Quarta tanda (21-11-2026):** | | |
| Waves GTR Amp Mono: Clean, Punchy, Edgy, Inferno, Modern | JAZZC, DELUXE, UKROCK, ANGEL, RACKAMP | **Refets amb el processador propi** (abans, tots cinc eren el Guitar Amp de la M32, igual). Mesurats sense caixa a DRIVE 1 i 5 i amb caixa: per a cada model, els filtres abans i després de saturar, la forma de la saturació, el DRIVE (~2,5 dB per pas), la compressió (UKROCK) i la caixa. Error de resposta: 0,4-1,5 dB rms (UKROCK molt saturat: 2-3 dB, els greus); caixa 1,6-3 dB rms (ressonàncies estretes); guany a 1 kHz < 1 dB. THD: RACKAMP 58 % contra 90 % (el GTR fa més harmònics que una ona quadrada). Els controls de to (BASS 210 Hz, MID 1 kHz, TREBLE 3,5 kHz, PRESENCE 10,6 kHz) surten de l'exploració del GTR Clean. No són els amplificadors de la WING: en donen el caràcter. Els detalls i les suposicions (MASTER, SAG, BRI, MID BOOST, BOTTOM, PRE AMP, BUZZ, PUNCH, CRUNCH), a cada fitxer |
| Brigade, Waterfall, Doubler2, S1 Imager, Lion 68, Dream 65, SoundShifter, Waves Tune, MaxxBass, Submarine, Aphex, DeEsser, PSE, Studer A800, Pultec HLF-3C, SuperTap | | Pendent (l'informe de la tanda: `FxProbe mesures/informe_tanda.txt`) |
| **Cinquena tanda (amb els vincles de FxProbe, 22-11-2026):** | | |
| UADx Lexicon 224 Digital Reverb (LgHall B) | HALL | Ajustat amb el pic, l'EDT i el T30 per octaves: DECAY fins a 10 s (abans, 5 s, el límit de la M32), creuament de BASS MULT a 450 Hz (abans, 250), aguts per sobre del DAMPING a 0,45 x DECAY (abans, 0,35) i primeres reflexions 1,6 ms després del PRE DLY (abans, 19 ms). Amb l'ajust del Lexicon, el T30 a <= 0,07 s a totes les octaves. Només la WING: la HALL de la M32 no canvia (valors interns #48..#53) |
