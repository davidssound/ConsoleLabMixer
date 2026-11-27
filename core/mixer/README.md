# core/mixer — el nucli del Console Lab Mixer

Un mesclador independent de les taules: tantes tires com calgui, encaminament lliure i (aviat) plugins externs.
Sense JUCE: es prova amb `mixer_tests` (des de `tests/`). Fa servir el nucli copiat de M32Emu (`core/`).

| Fitxer | Què fa |
|---|---|
| `MixerState.h` | L'estat que fa servir el motor: `StripCfg` (una tira), `SendCfg`, `OutCfg`, `MixState`; `InsertProcessor` (la interfície dels plugins, que allotja l'app) |
| `MixerModel.h` | L'escena en JSON (`.clmix`) i els canvis: crear i esborrar tires, valors per camí (`"gate/thr"`, `"eq/bands/2/g"`, `"sends/0/lvl"`), envios sense bucles (`canSend`), sortides físiques, `state()` |
| `MixerEngine.h` | El so: el pla (ordre i nivells del graf, retards), el processat de cada tira i el pas del pla al fil d'àudio |
| `TaskPool.h` | Reparteix les tires d'un nivell entre fils (els nuclis), sense memòria nova ni bloquejos al fil d'àudio |
| `FxInsert.h` | Els efectes de Console Lab com a inserts: `FxInsert` (una `fxkit::Unit` com a `InsertProcessor`) i `FxRack` (per uid) |

## Les tires

L'ordre és sempre per grups: canals, busos, mains, matrius (`Model::groupOrder` en obrir una escena; `addStrip` i
`moveStrip` no en surten). Totes iguals: **canal**, **bus**, **matriu** i **main** només canvien els valors de quan es creen (un canal agafa la
primera entrada física lliure i envia al primer main; un bus envia al main; un main nou surt per les sortides 1-2 si són
lliures) i com es mostren. Qualsevol tira pot tenir entrades físiques i rebre envios.

La pàgina CANALS -> TOTS pot tenir un ordre lliure (`allOrder` a l'escena: canals, busos, mains i matrius barrejats).
Només és per mostrar-les: l'ordre del model no canvia. `allOrder()` torna aquest ordre (o el del model, si no n'hi
ha); les tires noves van després de l'última de la seva mena, i les esborrades no hi surten. `moveInAll` el canvia i
`clearAllOrder` el treu (PER GRUPS).

El color de cada tira (`color`: RRGGBB; `colour`, `setColour`) el tria l'usuari. Un número (les escenes d'abans) o
"" vol dir cap. No toca el so (no és a `sig`).

Cada tira: entrades (físiques i envios) → guany i fase → LO CUT / HI CUT → **GATE** → **EQ** (fins a 8 bandes, les de la
M32: LCUT, LSHV, PEQ, VEQ, HSHV, HCUT) → **COMP** → inserts → *pre* → mute, fader, pan → *post* (sempre L/R).

Els llocs GATE i COMP fan servir el processador propi de la WING (`wing::Engine::NativeChain`): qualsevol dels 32 models
de `wingdyn/` o un circuit de Console Lab (LA-2A i 1176), amb les mateixes claus que a la WING. El Wave Designer
(WAVE) i el Transient Designer (circuit) (SPLTD-C) els fa sonar `fxkit::dyn` (`DynSlotCfg::kit`; al motor, `gateK` i
`dynK` en lloc del `NativeChain`): vegeu `fxkit/dyn/README.md`.

## Envios (graf lliure)

Un envio va d'una tira a una altra, amb nivell, pan, ON i presa: **in** (després del guany d'entrada), **pre**
(abans del fader) o **post**. Als **busos** mana el mode del bus (`"mode"`: `pre`, `post` o `sub`, `Model::busMode`)
sobre el `tap` de cada envio; `sub` (subgrup) va al motor com a post a 0 dB i sense pan (el `lvl` i el `pan` de l'envio
es guarden, per si el bus torna a PRE o POST). Les escenes sense `"mode"`: `busModes()` el treu dels envios. Es pot enviar de qualsevol tira a qualsevol altra mentre no faci un bucle: el model no
ho deixa (`canSend`), i el motor descarta el que en faci un. Mono / estèreo: a una tira mono hi arriba (L+R)/2; d'una
presa mono a una tira estèreo, pan de potència constant; d'estèreo a estèreo, balanç.

## Solo i monitor

El monitor és una suma a part que es fa després de totes les tires (al fil d'àudio, sense paral·lel: només suma). Hi
arriben les tires amb **SOLO** (`Model::setSolo`; els canals amb la presa `mon/chTap`, PFL = `pre` per defecte; busos,
matrius i mains amb `mon/busTap`, AFL = `post`) o, si no n'hi ha cap, la font `mon/src` (post). Una presa mono arriba
igual als dos costats (0 dB); una d'estèreo, L a L i R a R. Després: MONO, el nivell (`lvl`) i el DIM (`dim`, `dimDb`).

- Els solos **no són de l'escena**: el model els guarda a part (`soloed()`), no es desen i no canvien `version()`
  (no cal desar), però sí `stateVersion()` (cal un pla nou). EXCLUSIU (`mon/excl`): encendre'n un apaga els altres.
- Una sortida física amb `"strip": -2` (`kMonitorId`) treu el monitor (`"side"`: L o R). Els valors del monitor es
  llegeixen i s'escriuen com els d'una tira, amb l'id `kMonitorId` (`getNum (kMonitorId, "lvl")`).
- Latència: les fonts del monitor s'alineen entre elles i com a mínim amb les sortides del main; el solo no canvia mai la
  latència del main.
- Sense clics: una font nova entra amb una rampa des de zero; la que surt es queda un pla més amb guany 0 (rampa a zero).

## Latència

Cada tira en té una (el 1176 (circuit): 31 mostres; els plugins: la que diuen). El motor calcula quan arriba el senyal
a cada tira i retarda cada envio (i les entrades físiques d'una tira que també rep envios) perquè tot arribi alineat.
Les sortides físiques s'alineen al senyal que arriba més tard. `Engine::latency()` és la més gran de les sortides: les
de les tires i, si el monitor surt per alguna sortida, la del monitor (si només surt el monitor, com amb uns cascos,
és la seva). La de cada tira a l'últim pla:
`Engine::stripLatency (id)` (la interfície la mostra a la caixa INSERTS).

**Sense talls quan la latència canvia.** Abans, un retard que passava de 0 a L començava buit (L mostres de silenci a
tota la mescla) i un que canviava saltava (clic). Ara:

- Els retards de compensació (`Delay`) treballen sempre, també a 0 mostres (`pass`: si no hi ha retard ni fos, només
  desen el so i no copien). Així tenen el so d'abans, i quan el retard canvia, fan un fos encreuat del retard vell al
  nou (`kFadeMs` = 20 ms, corba de cosinus). Capacitat mínima 8192 mostres. Si cal més, se'n fa un de nou que, el
  primer cop que sona, copia el so i l'estat del vell (`prev`, `seed`).
- El retard de les entrades físiques només el tenen les tires que reben envios (les altres no l'han de menester mai).
- Els inserts (`StripDsp::runInserts`): un que entra (o s'encén) deixa passar el sec durant la seva latència (mentre
  s'omple) i després fon cap al processat; un que s'apaga, fon cap al sec i després ja no es processa. La primera
  vegada que sona una tira, sense fos. Si se'n treu un d'encès, l'app primer l'apaga i el treu 150 ms després.
- Prova: "Sense talls quan canvia la latència" (DC: la sortida no es mou; sinus: cap salt). Amb el motor d'abans,
  la sortida baixava a 0.

## RTA

L'analitzador de l'EQ (`m32::Rta`, de `core/Rta.h`: FFT de 4096 punts, finestra de Hann) és un de sol al motor i
mira una sola tira: `Engine::setRta (id, postEq)` (-1: cap, no costa res). El fil d'àudio llegeix la tira i la posició
un cop per bloc i aquella tira hi posa el seu so (en mono, (L + R) / 2) abans de l'EQ (després del GATE) o després
(abans del COMP). La interfície en demana l'espectre amb `rtaSpectrum (db, bandes)`, que torna false si des de l'última
vegada no ha arribat res. Prova: "RTA de l'EQ" (un sinus d'1 kHz a -6 dBFS, PRE i POST d'una banda de +12 dB, l'altra
tira, apagat).

## Fils

- **Fil de missatges:** `Model` → `state()` → `Engine::publish()` fa un pla nou (ordre, nivells, retards, objectes de
  cada tira) i el deixa al fil d'àudio sense bloquejar. `collect()` esborra els plans vells. Els objectes de cada tira
  (filtres, envolupants) es conserven entre plans: el processat només es torna a configurar si canvia (`sig`: tot
  menys els envios, el nom, el color, el fader, el pan, el mute i els inserts).
- Tot el que fa servir el fil d'àudio (objectes de les tires, envios, retards de compensació, plugins) el pla ho guarda
  amb `shared_ptr`: si el registre en fa un de nou o el treu, el vell viu fins que el pla es retira i s'esborra a
  `collect()`. Res de punters crus al pla (prova: "canvis de latència i d'envios retardats mentre sona").
- **Fil d'àudio:** pren el pla nou a l'inici del bloc i fa els nivells del graf l'un darrere l'altre. Les tires d'un
  nivell no depenen l'una de l'altra i es fan en paral·lel: cada tira **llegeix** el que li arriba de les seves fonts i
  només escriu els seus buffers. Surt igual bit a bit que en sèrie (prova).
- **Mesuradors** (`Meters`): pics que la interfície llegeix i posa a zero, menys `gateGr`. `gateGr` és la reducció del
  GATE **d'ara**: el GATE es processa a trossos de `kGateMeter` (32) mostres i es desa el `grDb` de l'últim. Així la
  barra segueix l'atac, el hold i l'alliberament (un pic del bloc ensenyaria la porta tancada mentre s'obre). Sona
  igual: el processador guarda l'estat mostra a mostra. Prova: "barra del GATE".
- **ATTACK del GATE:** com diu el manual de la WING, el temps que tarda a recuperar uns dos terços de la reducció (una
  constant de temps: al cap de l'ATTACK queda la reducció · e^-1). No és el temps d'obrir-se del tot (que és unes 4
  vegades més). Prova: "GATE / EXP ATTACK ... recupera dos terços" (el processador és del nucli, `GateProc`).
- Rendiment (Apple Silicon, 128 canals amb GATE i COMP, 16 busos, 96 kHz, buffer 512): ~50 % en un fil, ~12 % amb 8.
- **Fils actius** (`TaskPool::setActive`): l'app en posa segons la feina del nivell més ample (`Engine::parallelWork`:
  una tira = 1, un plugin = 4 més; un fil per cada 8). Amb buffers petits, cada nivell del graf espera el fil més lent:
  un fil de més és una ocasió més que el sistema el desperti tard. Els fils giren esperant feina el 35 % del període
  (`setSpin`, fins a 300 us) i després dormen. `refreshThreads` torna a cridar `onSetup` a cada fil: l'app hi posa
  el temps real (`THREAD_TIME_CONSTRAINT_POLICY` amb el període de la targeta) i l'uneix al workgroup de la targeta.
  Mesurat (96 kHz / 64, una escena de 22 tires amb 4 plugins): el pitjor bloc passa de 50-230 % (8 fils normals) a
  30-45 %.

## Desfer

`snapshot()` torna l'escena sencera en JSON compacte i `restore (text)` hi torna (com `load`, però es queden els
solos de les tires que encara hi són). La història és de l'app (`Session`: `undo`, `redo`, `watchHistory`): cada pas
és una foto, i els canvis seguits en fan un de sol (es tanca quan fa 0,4 s que no canvia res i no hi ha cap botó del
ratolí premut). Un plugin tret guarda el seu últim estat (`PluginRack::closedStates`) perquè desfer el torni igual.

## Copiar i enganxar seccions

`copySection` / `pasteSection` (`"gate"`, `"eq"`, `"dyn"`): tota la secció (model, ON, valors). `pasteSection` no
enganxa el que no és vàlid (un model de dinàmica que no existeix, una EQ sense bandes) i omple els valors que hi faltin.
L'app la passa pel porta-retalls del Mac en JSON (`consolelab.mixer.section`).

Una tira sencera: `copyStrip` (el JSON de la tira) i `pasteStrip (id, tira, mòduls, newUid)`. Els mòduls es sumen
(`ModInput`, `ModGate`, `ModEq`, `ModDyn`, `ModInserts`, `ModSends`, `ModFader`, `ModName`; `ModAll`). Torna quants
n'ha enganxat.
- `ModInput`: trim, inv, lc, hc. L'entrada física i `stereo` no.
- `ModInserts`: substitueix els inserts, cada un amb un `uid` nou (`newUid`), perquè és un altre plugin o efecte amb el
  mateix estat. L'app hi ha copiat abans l'estat dels plugins (`PluginRack::captureStates (model, id)`).
- `ModSends`: substitueix els envios; només els que `canSend` (sense bucles).
- `ModFader`: fdr, pan, mute. `ModName`: name, color.

L'app la passa pel porta-retalls en JSON (`consolelab.mixer.strip`, amb un `token` per saber si és de la mateixa
escena), i el diàleg `PasteStripDialog` tria els mòduls i les tires.

## Efectes nostres (inserts)

`FxInsert.h`: un insert `"type": "fx"` és com un efecte de la WING (`"mdl"`, `"fxmix"` i les claus del model;
`Model::addFxInsert` el crea amb els valors per defecte; `Model::setFxModel` en canvia el model i es queden l'ON, l'uid
i el MIX). L'efecte és una `fxkit::Unit` (`fxkit/FxUnit.h`, compartit amb M32Emu): sona amb el mateix que la WING (un
motor de la M32, el processador propi o el Combinator). `FxRack` (fil de missatges) en guarda una per uid i li passa
l'estat quan canvia (`Unit::setState`); el fil d'àudio el copia a l'inici del bloc si ningú no l'està escrivint (no
espera mai: si cal, al bloc següent). La unitat es prepara quan es crea (res de memòria nova al fil d'àudio). Els inserts no són al `sig` de la tira: moure un paràmetre
d'un efecte no la reconfigura. Proves: un ST-DL (el retard surt on toca), MIX a 0 (sec exacte), els 64 models: els 63 de la WING i la PSA-1 (circuit) (sense
NaN, cap mut) i canvis mentre sona.

## Plugins (inserts)

L'app (`src/PluginRack.h`) obre els plugins VST3 / AU i els dona al motor com a `InsertProcessor`
(`InsertResolver`, des de `Model::state`). A l'escena, cada insert porta `uid`, `name`, `maker`, `format`, `desc` (la
`PluginDescription` de JUCE en XML) i `state` (base64). L'estat es copia a l'escena abans de desar (`Model::setQuiet`:
no compta com a canvi, i no fa reconfigurar la tira). Si el plugin canvia de latència, es fa un pla nou. Prova:
`"Console Lab Mixer" --plugin-selftest` (els AU d'Apple: so, latència compensada, estat, treure'n un).

## Pendent

- Els efectes de la M32 (`m32::fxTypes()`) als inserts (ara hi ha els de la WING).
