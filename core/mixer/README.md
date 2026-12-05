# core/mixer — el nucli del Console Lab Mixer

Un mesclador independent de les taules: tantes tires com calgui, encaminament lliure i (aviat) plugins externs.
Sense JUCE: es prova amb `mixer_tests` (des de `tests/`). Fa servir el nucli copiat de M32Emu (`core/`).

| Fitxer | Què fa |
|---|---|
| `MixerState.h` | L'estat que fa servir el motor: `StripCfg` (una tira), `SendCfg`, `OutCfg`, `MixState`; `InsertProcessor` (la interfície dels plugins, que allotja l'app) |
| `MixerModel.h` | El xou en JSON (`.clmix`) i els canvis: crear i esborrar tires, valors per camí (`"gate/thr"`, `"eq/bands/2/g"`, `"sends/0/lvl"`), envios sense bucles (`canSend`), sortides físiques, `state()` |
| `MonitorStream.h` | El monitor d'un control a l'altra banda de la xarxa: el coixí (que s'adapta sol), el remostrejador que segueix el rellotge del motor i els trossos perduts (amagats) |
| `Sync.h` | Un motor, diversos controls: cada control té una còpia del xou (un altre `Model`) i es passen els canvis (ops), no el xou sencer: `diff` / `apply`, `Mirror`, `Hub` (el motor) i `Control` (un control) |
| `MixerEngine.h` | El so: el pla (ordre i nivells del graf, retards), el processat de cada tira i el pas del pla al fil d'àudio |
| `TaskPool.h` | Reparteix les tires d'un nivell entre fils (els nuclis), sense memòria nova ni bloquejos al fil d'àudio |
| `FxInsert.h` | Els efectes de Console Lab com a inserts: `FxInsert` (una `fxkit::Unit` com a `InsertProcessor`) i `FxRack` (per uid) |
| `ProEq.h` | L'EQ de les tires: una emulació de la FabFilter Pro-Q 3 (Zero Latency). `pq::Band` -> biquads (`design`), `magDb`, `tick`; les bandes dinàmiques (`Dynamics`); l'EQ sencera d'una tira (`Eq`) |
| `Shown.h` | Quins models surten als menús de l'app (GATE, DINÀMICA, + EFECTE) i el nom sense "WING " |
| `Scenes.h` | Les escenes del xou: escenes (cançons) amb parts (sub-escenes), cadascuna una foto amb el seu abast i, si vol, una hora de timecode; cridar-les (`Model::recall`), GO / anterior, Program Change, MSC, `cueAt` |
| `Timecode.h` | El timecode: hores i fotogrames (24, 25, 29,97 DF, 30), el lector d'LTC (fil d'àudio), l'MTC, el GO del MSC i un generador d'LTC (proves) |
| `Recon.h` | Reconèixer què entra per cada canal (la prova de so): de les etiquetes d'un classificador de sons i de l'espectre, l'instrument i la proposta (nom curt, color, LO CUT, EQ i COMP de partida) |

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
"" vol dir cap. `colorStrong` (`colourStrong`, `setColourStrong`): FORT, el tenyit es veu més. No toquen el so (no
són a `sig`).

Cada tira: entrades (físiques i envios) → guany i fase → LO CUT / HI CUT → **GATE** → **EQ** (la Pro-Q 3: fins a 24
bandes, també dinàmiques; vegeu "EQ") → **COMP** → inserts → **DELAY** → *pre* → mute, fader, pan → *post* (sempre L/R).

**DELAY** (`"dly": { "on", "ms" }`, 0..`kMaxDelayMs` = 500 ms; `StripCfg::dlyOn`, `dlyMs`): no és a `sig` i no compta a
la latència (`lat`): és el retard que es vol, i la compensació el respecta. El motor fa el `Delay` de la tira
(`RegStrip::dly`, `PlanStrip::dly`) la primera vegada que s'encén, ja de la mida màxima (no creix mentre sona: 64 K
mostres per canal a 96 kHz), i el guarda mentre la tira hi és; apagat, treballa a 0. Els canvis fan el fos del `Delay`
(`kFadeMs`). Un `Delay` nou encara no té el so d'abans (`Delay::hist`): comença a 0 i fon cap al temps, el que surt
d'abans que hi entrés res és silenci i el començament entra amb un fos (si no, el so retardat començaria de cop: un
clic). Proves: "DELAY de les tires".

Els llocs GATE i COMP fan servir el processador propi de la WING (`wing::Engine::NativeChain`): qualsevol dels 32 models
de `wingdyn/` o un circuit de Console Lab (LA-2A i 1176), amb les mateixes claus que a la WING. El Wave Designer
(WAVE) i el Transient Designer (circuit) (SPLTD-C) els fa sonar `fxkit::dyn` (`DynSlotCfg::kit`; al motor, `gateK` i
`dynK` en lloc del `NativeChain`): vegeu `fxkit/dyn/README.md`.

**Un plugin al lloc GATE o COMP:** `"mdl": "PLUGIN"` i `"plugin": { ... }`, amb els camps d'un insert de plugin
(`Model::setDynPlugin`; un altre model, `setDynModel`, el treu). `state()` el demana a l'`InsertResolver` amb
`kGateSlot` / `kDynSlot` com a posició, i va a `DynSlotCfg::proc`. El motor el fa sonar al lloc (el GATE, abans de
l'EQ), amb el mateix fos que els inserts quan s'encén o s'apaga (`faded`), i en compta la latència i la feina (com un
insert). `Model::pluginPaths (id)` diu on són tots els plugins d'una tira (`"gate/plugin"`, `"dyn/plugin"`, `"ins/k"`):
l'app hi copia l'estat (`PluginRack::captureStates`). Copiar-lo (`pasteSection`, `pasteStrip`) li dona un `uid` nou
(`Model::freshUid`): és un altre plugin amb el mateix estat. El plugin no és a la signatura (`sig`): el seu estat no
reconfigura la tira. Proves: "Un plugin al lloc GATE / COMP" i, amb un AU d'Apple, `--plugin-selftest`.

## EQ (la FabFilter Pro-Q 3)

`ProEq.h`, sense JUCE. A l'escena: `"eq": { "on", "bands": [ { "on", "shape", "f", "g", "q", "slope", "dyn", "range",
"auto", "thr" } ] }`; `shape`: BELL, LSHV, LCUT, HSHV, HCUT, NOTCH, BP, TILT, FTILT; `slope` en dB/oct (0: Brickwall,
només els talls); `range` (dB, ±30; 0: estàtica), `dyn` (la dinàmica encesa; per defecte, no: `isDynamic` vol `dyn` i un rang), `auto`
(el llindar Auto) i `thr` (dBFS):
vegeu "Bandes dinàmiques". Fins a 24 bandes (`addEqBand`, `removeEqBand`, `eqBandCount`). Les escenes d'abans (l'EQ de
la M32: `"type"`) es converteixen en obrir-les i en enganxar una secció (`migrateEq`), amb el mateix so (la prova ho
compara: 0,001 dB); `migrateEq` també posa les claus de la dinàmica que hi faltin (`dynKeys`: apagada, rang 0, Auto).

**Com és la Pro-Q 3** (mesurada amb `--render-batch`: un impuls per unes 1.500 configuracions, a 48 i 96 kHz; les
referències per a la prova, `tests/proq3_refs.h`, les fa `tools/proq3/referencies.py`):
- **La Q** és √2 vegades la "de manual" (RBJ): Q 1 = Butterworth.
- **Bell:** la campana RBJ analògica (Q/√2). El tall és l'inversa exacta del realç.
- **Low / High Cut:** Butterworth d'ordre pendent/6. La Q multiplica la Q de la secció més ressonant (a fc: Q/√2).
  **Brickwall:** un el·líptic d'ordre 12 (0,0255 dB d'arrissat, 90 dB), la vora a fc; no depèn de la Q.
- **Low / High Shelf:** Butterworth de prestatgeria d'ordre pendent/6 (|H(w)|² = |H1(w^n)|², la meitat del guany a
  f). La Q també multiplica la secció més ressonant, però amb una corba pròpia (`shelfQ`: Q 1 = 0,707, Q 3 = 1,18,
  Q 20 = 2,89), que no depèn del guany.
- **Tilt Shelf:** una High Shelf de 2G, de -G a +G.
- **Notch / Band Pass:** un Butterworth d'ordre pendent/12 (amunt; 6 i 12 dB/oct: 1) passat a elimina-banda /
  passa-banda (p = Q/√2 · (s + 1/s)).
- **Flat Tilt:** una corba fixa (en Hz, no depèn de f), d'uns G/5 dB per octava, amb 0 dB a f: sis prestatgeries de
  primer ordre ajustades a la Pro-Q (0,08 dB de ±3 a ±24 dB).
- **El pas a digital** (el que fa que s'assembli a dalt de tot): cada secció de segon ordre és un biquad amb la
  magnitud (|H|²) de l'analògica a cinc punts: DC, f0, (1 - 1/qc)·f0, (1 - 0,05/qc)·f0 (qc: la Q, entre 1,25 i 10) i
  Nyquist, on hi posa el valor analògic de clamp(1,2·f0, 0,9·Ny, Ny) (les prestatgeries: el de Nyquist). És un sistema
  lineal de 5×5 en la base φ0 = cos²(w/2), φ1 = sin²(w/2), φ2 = 4·φ0·φ1, i es factoritza a fase mínima. A la campana,
  és exacte (0,000 dB). Els talls i el Notch tenen els zeros exactes ((1 - z⁻¹)², o al cercle a f) i ajusten la resta
  a tres punts; les de primer ordre, a tres (DC, f0, 0,9·Ny); el Brickwall, la bilineal amb el pre-warp a fc. Si una
  secció no surt (o la bilineal s'acosta més a l'analògica), la bilineal.

**L'error que queda** (prova "EQ: la FabFilter Pro-Q 3", 431 bandes): campana 0,002 dB; la resta, fins a fs/10, menys
de 0,6 dB; més amunt, fins a ~5 dB en els casos extrems (a 48 kHz, talls i Notch de Q 0,2 a 10 kHz). Les campanes amb
pendent de la Pro-Q (el paràmetre hi és, però la interfície no l'ensenya) i els modes Natural / Linear Phase no hi són.

### Bandes dinàmiques (`pq::Dynamics`)

Com la Pro-Q 3: "Dynamic Range", "Dynamics Enabled", "Threshold" (o Auto). Només les formes amb guany (`hasGain`: Bell,
Low / High Shelf, Tilt Shelf, Flat Tilt; als talls, el Notch i el Band Pass el rang no hi fa res, com a la Pro-Q). El
guany de la banda va de `g` a `g + range` segons el nivell. Mesurat amb `--render-batch` (unes 400 configuracions; les
referències de la prova, `tests/proq3_dyn_refs.h`, les fa `tools/proq3/dinamica.py`):
- **El detector:** cada banda escolta l'entrada de l'EQ (no la sortida: no depèn del guany de la banda), els dos
  canals lligats (el més alt). Un filtre d'estat variable de 2n ordre (bilineal amb pre-warp a f, com el de la Pro-Q)
  amb Q_d = 1,0607·q (= 1,5 · la Q de RBJ): passa-banda de guany 1 (Bell, Tilt, Flat Tilt amb q 1), passa-baix (Low
  Shelf) o passa-alt (High Shelf); el pendent no hi compta. El nivell és el pic, amb un hold de mig període de la
  freqüència més baixa que passa (la vora de -3 dB; com a mínim 2,5 ms) i després baixa de pressa.
- **La corba:** per sobre del llindar, la sortida de la banda es queda al llindar (1:1: guany = llindar - nivell) fins
  al rang; a l'entrada, una rodilla quadràtica d'amplada W = 3 + 7·rang²/150 + B. B (0 - 15 dB) són 3 dB per cada octava
  que abasta la banda per sobre de 2,95: a la campana, entre els punts a -9,9 dB del passa-banda del detector (per
  dalt, fins a 29,4 kHz); Low Shelf 3·log2(f/159), High Shelf 3·log2(3730/f) (no depenen de la Q); Tilt, 0. Rang
  positiu: el mateix, girat. Amb la Pro-Q, 0,02 dB (campana) i 0,1 dB (prestatgeries).
- **El llindar Auto:** max(P, -40 dBFS) - |rang|; P són els pics detectats (pugen de cop i baixen 1,8 dB/s). El rang
  sencer, als pics més forts d'ara. Amb la Pro-Q, 0,15 dB rms.
- **Els temps**, sobre el guany (en dB): l'atac depèn de f i de la Q (taula a 100 Hz - 10 kHz i Q 0,1 - 4, de 0,3 a
  11 ms: més lent amb Q baixa i a baix); l'alliberament en dues etapes: una lenta (es carrega en 47,5 ms, torna en
  242,5 ms) i la sortida, que hi va en 55 ms. Després d'una reducció llarga, en S; després d'una de curta (que no ha
  carregat la lenta), més de pressa. Igual a totes les freqüències. Amb la Pro-Q, 0,07 dB rms.
- No hi ha el sidechain extern de la Pro-Q.

**`pq::Eq`** (al motor i a les proves): totes les seccions en cascada (double, transposada II) i la dinàmica de les
bandes dinàmiques. `configure` (al fil d'àudio, quan canvia `sig`; sense memòria nova) fa els biquads de totes les
bandes enceses; moure una banda no esborra l'estat de les seccions (sense clics), ni el de la dinàmica si continua sent
dinàmica amb la mateixa forma. `process` va a trossos de 16 mostres quan hi ha bandes dinàmiques: el detector de cada
una, i si el guany s'ha mogut més de 0,01 dB, els biquads de la banda es refan (`design`). Cost: 24 campanes dinàmiques
en estèreo, un 3 % d'un nucli; 24 prestatgeries de 48 dB/oct, un 9 % (la mateixa EQ estàtica, un 0,2 %).

**Al motor:** `StripDsp::eq` (`pq::Eq`); `Meters::eqDyn` porta la variació d'ara (dB) de cada banda, per al gràfic.

## Envios (graf lliure)

Un envio va d'una tira a una altra, amb nivell, pan, ON i presa: **in** (després del guany d'entrada), **pre**
(abans del fader) o **post**. Als **busos** mana el mode del bus (`"mode"`: `pre`, `post` o `sub`, `Model::busMode`)
sobre el `tap` de cada envio; `sub` (subgrup) va al motor com a post a 0 dB i sense pan (el `lvl` i el `pan` de l'envio
es guarden, per si el bus torna a PRE o POST). Un bus nou: `addStrip (Kind::Bus)` el fa POST; `addBus (mode)`, amb
el mode que es vulgui (el menú Canal i la llista de canals). Les escenes sense `"mode"`: `busModes()` el treu dels envios. Es pot enviar de qualsevol tira a qualsevol altra mentre no faci un bucle: el model no
ho deixa (`canSend`), i el motor descarta el que en faci un. Mono / estèreo: a una tira mono hi arriba (L+R)/2; d'una
presa mono a una tira estèreo, pan de potència constant; d'estèreo a estèreo, balanç.

## Solo i monitor (un per control)

**Cada control té el seu monitor** (els cascos del seu operador): els seus solos i els seus valors. No són del xou i no
passen d'un control a un altre. El motor en fa un per a cada control connectat (`MixState::mons`, cada un amb la seva
`key`) i el so de cada un va al seu `MonRing`; l'app l'envia per la xarxa al seu control (`src/MotorServer.h`), que el
treu per la targeta d'aquell ordinador (`MonitorStream`, a sota; `src/MonitorOut.h`). Un control també el pot demanar
directe a dues sortides de la targeta del motor (`MonCfg::phys`; p. ex. uns cascos sense fils com a cue): sense xarxa.

Un monitor és una suma a part que es fa després de totes les tires (al fil d'àudio, sense paral·lel: només suma). Hi
arriben les tires amb **SOLO** d'aquell control (els canals amb la presa `chTap`, PFL = `pre` per defecte; busos,
matrius i mains amb `busTap`, AFL = `post`) o, si no en té cap, la seva font `src` (post; 0: el primer main; -1: cap;
una tira que no hi és: el primer main). Una presa mono arriba igual als dos costats (0 dB); una d'estèreo, L a L i R a
R. Després: MONO, el nivell (`lvl`) i el DIM (`dim`, `dimDb`). Al final, el mesurador (`Engine::monitorMeters (key)`) i
el `MonRing` (si en té: el control en vol el so). Amb `phys >= 0`, també directe a les sortides `phys` i `phys + 1`
(després de les sortides del xou: hi trepitja el que hi surti; si `phys` és l'última, sola, L + R a mitges).

- **Al `Model`** (el d'un control): els solos (`soloed()`, `setSolo`, `clearSolo`; EXCLUSIU, `excl`: encendre'n un apaga
  els altres; SOF › CUE, `sofCue`: el fa el control, que encén el SOLO del bus del SOF; el motor no el mira) i els valors (`monitor()`, `setMonitor`; es llegeixen i s'escriuen com els d'una tira, amb l'id
  `kMonitorId`: `getNum (kMonitorId, "lvl")`). No es desen, no canvien `version()` (no cal desar, no fan cap pas de
  desfer) però sí `stateVersion()` (`soloVersion()`, `monitorVersion()`). `monitorCfg (solos, valors)` fa un `MonCfg`
  amb les tires d'ara: el motor el fa per a cada control amb el que aquell li ha dit. Les escenes no el criden (ja no hi
  ha l'abast MONITOR ni el SAFE "mon"). Els xous d'abans (`"mon"` a l'arrel i sortides amb `"strip": -2`, el monitor a
  la targeta del motor) en perden aquesta part en obrir-los (`load`).
- **`MonRing`** (`MixerState.h`): un escriptor (el fil d'àudio) i un lector (el fil que l'envia), sense bloquejar ni
  reservar memòria; si el lector no hi arriba, el que no hi cap es perd (`dropped`).
- Latència: les fonts d'un monitor s'alineen entre elles i com a mínim amb les sortides del main; el solo no canvia mai
  la latència del main. El monitor no compta a `Engine::latency()` (tampoc el que surt directe per la targeta).
- Sense clics: una font nova entra amb una rampa des de zero; la que surt es queda un pla més amb guany 0 (rampa a zero).
  Un monitor que se'n va (el control s'ha desconnectat) surt del registre.

### MonitorStream: el monitor a l'altra banda de la xarxa

El fil de la xarxa del control hi deixa el que arriba (`write`: el número de la primera mostra i la freqüència del
motor) i la targeta del control l'en treu al seu ritme
(`read`). Entremig, un coixí i un remostrejador: el filtre sinc del pont de la xarxa d'àudio (`xarxa/XarxaPont.h`,
`SincTable`) llegeix a posicions fraccionàries, amb la ratio de les dues freqüències corregida per un llaç PI sobre el
so que hi ha al coixí (segueix la diferència entre els dos rellotges, fins a un 0,2 %).

El coixí s'adapta sol: comença a 20 ms (com a mínim, el que es llegeix de cop i el filtre, més 3 ms); si es queda sense
so, un tall (`dropouts`), 8 ms més i torna a començar quan n'hi ha arribat el coixí sencer; cada 10 s, si després de
cada lectura n'ha sobrat més de 3 ms, es fa una mica més petit (fins a 4 ms) sense arribar a fer cap tall.

El so arriba per UDP (`src/MonitorOut.h`), i es poden perdre trossos o arribar tard. Un forat (un salt endavant de menys
d'un segon) s'amaga: hi va el so d'abans del forat al revés (comença igual que on s'ha quedat: cap salt), sencer
`kHold` mostres i després apagant-se en `kFade` (un forat llarg acaba en silenci), i el tros següent hi entra amb una
fosa de `kXfade` (`gapCount`). Un tros que arriba tard (el seu lloc ja s'ha amagat) o repetit es llença
(`lateCount`); un que torna més d'un segon enrere és un motor nou: continua. Dos fils poden escriure (el de l'UDP i el
de la connexió TCP, un moment, en canviar): `MonitorOut::Inbox` els fa passar d'un en un.

Proves: "Solo i monitor (un per control)" (els valors, PFL / AFL, EXCLUSIU, DIM, MONO, el nivell, la rampa, que no es
desa, els xous d'abans, dos controls alhora amb els seus solos i el seu nivell, la latència, `MonRing`) i "El monitor
a l'altra banda de la xarxa" (48 -> 44,1 kHz amb el rellotge del motor un 0,1 % més ràpid i 3 ms de joc a la xarxa:
cap tall; una encallada de 60 ms: un tall, el coixí creix i després es torna a fer petit; el so, net; per UDP, trossos
de 128 amb un de cada 40 perdut, un de tard i un de repetit: tots amagats o llençats, cap salt gran). Per la xarxa de
debò: `"Console Lab Mixer" --link-test`.

## Gravar

Les fonts són de l'escena: `"rec": { "src": [ { "strip", "tap" } ] }` (`Model::recSources`, `setRecSources`; sense:
el primer main, `post`; les tires esborrades no hi surten). El motor no les llegeix de l'escena: l'app les hi passa en
començar (`Engine::setRecord`, i un pla nou) i les treu en parar. Al pla, cada font (`PlanRec`) té el retard que la
deixa alineada amb la que arriba més tard (com les sortides: `tapT`), i un buffer L/R d'un tros. A cada tros, el fil
d'àudio les passa a un `Engine::RecordSink` (`record (k, L, R, n)`; `R` nullptr si la presa és mono: una tira mono
abans del fader). `setRecordSink` (fil de missatges) canvia el sink i espera que el fil d'àudio hagi acabat el tros
(`sinkBusy`): quan torna, el sink vell ja no rep res (la prova ho fa 300 vegades mentre sona; net amb TSan). L'app hi
posa `motor::Session::Recorder` (`src/MotorSession.h`): un `AudioFormatWriter::ThreadedWriter` (WAV) per font, que escriu al disc des d'un altre fil.

## Latència

Cada tira en té una (el 1176 (circuit): 31 mostres; els plugins: la que diuen). El motor calcula quan arriba el senyal
a cada tira i retarda cada envio (i les entrades físiques d'una tira que també rep envios) perquè tot arribi alineat.
Les sortides físiques s'alineen al senyal que arriba més tard. `Engine::latency()` és la més gran de les sortides (els
monitors no hi compten, ni quan surten directe per la targeta). La de cada tira a l'últim pla:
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

## Escoltar i reconèixer què entra (Recon.h)

**Al motor:** `Engine::setListen (ids)` (fil de missatges; val des del pla següent) i l'entrada de cada una d'aquestes
tires (`TapInput`: després del guany i la fase) va, a cada tros, al seu `MonRing` (L / R; una tira mono, el mateix a
tots dos). Ho fa el fil d'àudio després de tots els nivells, en sèrie (només copia). L'anell és al registre
(`reg.listen`, 64 K mostres) mentre la tira s'escolti: `listenRing (id)` el dona al lector (un sol lector, des de
qualsevol fil); una tira que surt de la llista o s'esborra el perd, i el vell ja no rep res. L'app (`src/MotorSession.h`)
el passa al classificador (`src/Escolta.mm`: el d'Apple, SoundAnalysis, 303 sons, a finestres d'1,5 s amb la meitat de
solapament, en una cua a part).

**`recon::Listener`** (un per canal): el so a blocs de 0,25 s (el nivell RMS i l'energia a cinc bandes: per sota de
100 Hz, 100-400, 400-2k, 2k-6k, per sobre de 6k; filtres de 2n ordre en cascada) i les finestres del classificador (de
quan a quan, les etiquetes). Només compten els moments forts: els blocs i les finestres fins a `kRangeDb` (12 dB) per
sota del màxim del canal, i per sobre de `kFloorDb` (-60 dBFS). Amb tota la banda tocant, cada micro sent els altres
instruments, però el seu és el que hi sona més fort. Guarda els últims 5 minuts. `evidence()`: la confiança mitjana de
cada etiqueta, l'espectre, quant ha sonat i el nivell més alt.

**`recon::decide`** (un canal): les etiquetes que ens diuen alguna cosa (`labelMap`) porten a un instrument
(`sources`: clau, nom, nom curt de la tira, família, LO CUT). Mana la concreta ("electric_guitar", tier 2) sobre la de
la família ("plucked_string_instrument", tier 1), a partir de 0,30. Correccions per l'espectre: un sintetitzador o una
guitarra amb l'energia per sota de 100 Hz (un 40 % o més) és un baix (la caixa d'una acústica, 100-250 Hz, no); una
pandereta o un shaker amb greus són els cables de la caixa. La bateria ("drum", "drum_kit", "bass_drum",
"snare_drum"...) la decideix l'espectre: charles (aguts i pocs greus), bombo (per sota de 100 Hz), caixa (si el
classificador la troba prou "caixa" i més que "bombo"), aeris (aguts) o tom.

**`recon::assign`** (tots els canals): sol, cada micro de la bateria s'assembla massa als altres. Si n'hi ha 3 o més,
es tornen a decidir comparats entre ells: el bombo, el que té més energia per sota de 100 Hz (i els que en tenen
gairebé tanta: dins i fora); el charles, el que en té més per sobre de 6 kHz (amb pocs greus); la caixa, la que el
classificador troba més "caixa" que "bombo"; la resta, aeris si tenen aguts (2 kHz amunt, un 10 %) i toms si no.
Mesurat amb el multipista d'un concert (bombo, caixa, charles, dos toms, dos aeris, baix, guitarra acústica, mandolina,
teclat, dos pianos, flauta i tres veus), a quatre trossos de 3 minuts a mig concert: n'encerta 13-15 de 17; la
bateria, gairebé sempre (sol fallar el charles quan gairebé no es toca: el micro sent més la caixa). Les veus
(`leadVoice`): el classificador només sap que canten; si n'hi ha més d'una "vox", la principal és la que ha sonat més
segons (a mig segon, la de més confiança) i les altres, veus de cor ("choir", why "cors"). Amb `assign (ev, fixed)`, si
n'hi ha una de principal triada (o pel nom), totes les que canten de les altres són de cor. `keyFromName` també
coneix els noms de la taula (CORS, COROS, BV, BACKING, VOX, LEAD...).
`assign (ev, fixed)`: els que s'han triat a mà (el desplegable de la finestra; `Escolta::fix`) ja ho són (why "triat",
confiança 1, també si no sonen), i la resta es decideix sense ells (la bateria, entre les peces que queden). L'app
(`src/Escolta.mm`) ho fa dues vegades: amb els triats (`Result::sense`: el que se sent, per a Reconeix les entrades) i,
a més, amb el que diu el nom de cada canal (`Escolta::setNames`, `keyFromName`; why "nom"; un de triat hi mana, i el
triat "?" vol dir com se sent): `Result::guess`, amb el qual es fan les propostes (Processa els canals, els AUTO). Un
canal anomenat ja no canvia d'instrument mentre se l'escolta.

**L'EQ de partida** (`eqFor`). El `Listener` també fa l'espectre fi: a cada bloc que sona, una FFT de 8192 punts
(finestra de Hann) a sisens d'octava (58 bandes, de 25 Hz a 20 kHz; `specFreq`), sumada per nivells de dB en dB (així
`spectrum()` torna la mitjana dels moments forts, com `bands()`, sense guardar cada bloc). `excess` diu quant
sobresurt cada banda: la mitjana de mitja octava menys la de dues octaves (el valor a la banda de la recta que passa
pel mig: al mig és la mitjana, i a les vores, on el voltant només és d'un costat, no hi ha el biaix de la inclinació),
només per sobre de 1,4 vegades el LO CUT i per sota de 16 kHz (un bony surt positiu; la inclinació general de
l'instrument, no). Cada instrument té una recepta (`baseRecipe`): talls que es busquen ('c': on sobresurt més dins
d'un rang, si és un cim de debò i fa `kMinExcess`, 1,5 dB, o més; 1,25 vegades el bony, a mig dB, de 2 dB fins al
màxim de la recepta; dos talls a menys d'un terç d'octava, el més fort), campanes ('b': un realç, o un buidat de
l'estil amb g negatiu; no si hi ha un tall a menys de mitja octava), prestatgeries d'aguts ('h') i de greus ('l', per
sobre del LO CUT) i un tall d'aguts ('x'). 'b', 'h' i 'l' s'adapten al que se sent (`adaptGain`, amb el que sobresurt
allà; a les prestatgeries, la mitjana de la zona): res si ja n'hi ha prou (un realç on sobresurt `kMinExcess`, un
buidat on hi ha un clot igual), i si no, la recepta menys la meitat del que sobresurt (on hi falta, més), fins a 1,5
vegades la recepta. Els talls (també el seu màxim) i les campanes i prestatgeries, per `kEqBite` (1,3: una mica més
que les receptes tal com són; abans, 1 i 2 dB).

**L'estil** (`eqStyles`, `eqStyle`, `recipe (key, perfil)`, `lcFor`): cada perfil de la mescla (`mixProfiles`) té el seu
so. Per als instruments que hi canvien, la recepta i el LO CUT propis (`StyleRecipe`: lc 0, el de l'instrument;
moves buit, la recepta de sempre; el LO CUT que dona `lcFor`, aquest un terç d'octava amunt, `kLcPush` 1,26, arrodonit a
5 Hz o, des de 200 Hz, a 10, menys al bombo, als baixos i als timbals, que es queden com són); per a la resta, la de sempre amb els talls per `cut`, els realços per `boost` i
`air` dB de més a les prestatgeries d'aguts que realcen (Jazz 0,75/0,6; Clàssica 0,6/0,4; Pop i Electrònica, +1 dB
d'aire). El primer, "Per defecte (pop-rock)", les receptes tal com són; un nom que no és cap perfil, també. El motor
el sap per `Escolta::setStyle` (el control l'hi diu: `syncEqStyle`, amb el perfil d'ara; un perfil desat al control,
el del perfil d'on surt: `profileBase`), i hi fa l'EQ i el LO CUT de partida (`Result::lc`) de les dues finestres i
dels AUTO. Més endavant: corbes objectiu per a cada instrument i estil, calibrades amb multipistes. Les freqüències, arrodonides (420 Hz,
3,4 kHz). Sense espectre, només la recepta. Els números del concert, d'aquí al final del paràgraf, són d'abans de
`kEqBite`. Al multipista del concert, a dos trossos: el bombo -4 dB a 540 Hz, el baix -5 a 190-200,
la guitarra acústica -4/-5 a 300-320, una veu -4 a 310-330 i -3 a 3,9 kHz (les mateixes freqüències als dos).

**El TRIM i el COMP de partida** (`compFor`, `compApply`). Primer el TRIM: els pics dels moments forts al NIVELL
(dBFS de pic). Després el compressor, i el seu GAIN, perquè els pics en surtin com hi entren. El `Listener` guarda, de
cada bloc i cada mil·lisegon, l'envolupant que veu un detector RMS de 10 ms (com el del compressor de la WING) i el pic
(`Block::env`, `pk`; mig dB en mig dB: `kEnvBins`). `peakLevel`: el pic dels moments forts, el 95è percentil del pic de
cada bloc (el pic típic d'un moment fort; un cop solt no el decideix). Cada instrument té una recepta (`compRecipe`:
ràtio, atac, alliberament, KNEE i la reducció que es vol de mitjana als moments forts; 0: no comprimeix).
`Listener::simulate` fa anar el compressor de la WING (`DynProc` de `core/ChannelStrip.h`: el detector RMS escalat a
pic de sinus, +3 dB; la corba amb el knee de KNEE·6 dB; l'atac, el HOLD de 20 ms i l'alliberament sobre la reducció en
dB) sobre els últims 60 s, amb el so més fort o més fluix el que hi canvien el LO CUT i l'EQ proposats (`filterChange`,
de l'espectre fi), i torna el volum (l'energia mitjana) i el pic dels moments forts abans i després, i quant baixa el
pic de cada moment fort (`grPk`: la mediana, bloc a bloc). `compFor` busca el llindar (bisecció, 8 passos) que fa la
reducció de la recepta, sense els límits del compressor, i el GAIN (-6..+24, a mig dB) = el pic a l'entrada del canal
menys el que arriba al compressor (el LO CUT i l'EQ: `inPk`) més el que en treu el compressor (`grPk`). No el 95è
percentil de la sortida: els cops ràpids (una "t", una "p") passen sencers abans que el compressor ataqui, i a la
sortida en sobresurten uns quants blocs; amb 6 s de so, segons quants n'hi caiguin al 5 % de dalt, saltava 2 dB. Com
que l'atac deixa passar els cops, els pics baixen menys que la mitjana: amb 5 dB de reducció, el GAIN sol ser de +2,5
a +5.

L'EQ no és només un canvi de nivell: també canvia la relació entre els pics i l'RMS que fa anar el compressor (en una
veu, -4 dB a 370 Hz i +2 dB a 3 kHz baixen l'RMS 2 dB i els pics 1,5, i el compressor en treu 2 dB més als pics del
que deia la simulació amb `filterChange`). Per això, els AUTOAJUST guarden els últims 12 s del so del canal
(`Escolta::keep`), i `Escolta::plan` els fa passar pel LO CUT (12 dB/oct) i l'EQ de debò (`pq::Eq`) i hi simula el
compressor (`compFor` amb `in`: el `Listener` del so filtrat, i el de l'entrada per als pics que n'han de sortir).
La finestra Processa els canals (tots els canals: en guardaria massa) continua amb l'estimació (`filterChange`; a la
prova, ±1,5 dB).
`compApply` (al control, amb el NIVELL i el TRIM d'ara): el TRIM (-24..+24, a mig dB) que porta els pics al NIVELL, el
llindar mogut igual (el compressor fa la mateixa feina) i el GAIN tal com és; `miss`, el que el TRIM no pot. Sense
tocar el TRIM, el llindar amb el d'ara. L'estimació estàtica (sense atac ni alliberament, i sense els +3 dB del
detector) s'equivocava uns 2 dB; amb la simulació, la prova hi arriba a 0,5 dB. El resultat es fa a la cua de
l'anàlisi (`Escolta::update`, cada segon: uns 2 ms per canal amb 60 s, i per a la mescla amb tota l'escolta, una simulació més
de fins a 5 minuts), no al fil de missatges del motor.

**La mescla de partida** (`mixTarget`, la taula de la MESCLA AUTO; `mixLevel` i `mixFaders`, els faders d'un cop, que la
finestra Processa els canals ja no posa: els porta la MESCLA AUTO; es queden per a les proves): on va cada instrument
respecte de la veu principal, en LU (`mixTarget`: veu 0, bombo -4, caixa i baix -5, veus de cor -6, guitarres -6/-7, toms -8, aeris
-10, charles -14, públic -18; si no se sap què és, -10). Es pot canviar (Canal → Prioritats de la mescla...):
`MixTargets`, només els canviats (la clau; "*", quan no se sap què és), que el control desa com a text
(`mixTargetsText`, `parseMixTargets`: "kick=-2;vox=0;*=-12"; les claus que no són de la taula, fora; de -40 a +20), i
`mixTarget (key, custom)` els fa servir abans que els de la taula. Els perfils (`mixProfiles`: Rock, Jazz, Xerrada...,
18 de fàbrica, cadascun amb una descripció) són també canvis sobre la taula, en el mateix text; el primer, cap (la
taula tal com és). Els que es desen al control: `userProfilesText`, `parseUserProfiles` (un per línia, el nom i la
taula separats per un tabulador). `withoutDefaults` treu els que són com a la taula (per comparar-ne dues: si la d'ara
encara és la del perfil). El volum que tindrà cada canal a la sortida de la tira
(`mixLevel`): l'RMS dels moments forts (la mitjana de l'energia dels últims 60 s, `Listener::kRecentSecs`; amb `all`,
de tota l'escolta: `inAll`, `outAll`, el mateix compressor sobre tot el que guarda el Listener, com a molt 5 minuts,
una simulació més per canal) després del compressor (`CompPlan::out`, sense el GAIN) més el GAIN, el TRIM
que s'hi posa i el que hi afegeix la ponderació K (`filterChange` amb `kw`: l'espectre fi filtrat pel LO CUT i l'EQ,
amb i sense la ponderació K de l'ITU-R BS.1770, `kWeightDb`); sense COMP, abans del compressor (`in`), i sense LO CUT
ni EQ, sense el seu canvi (`shift`). Els faders (`mixFaders`): cada canal on li toca, i el que n'ha de pujar més, a 0
dB (cap per sobre; fins a -60). A la prova (veu, charles i guitarra acústica, de debò pel motor), el volum ponderat K
que se sent de cada un, amb el seu fader, queda a 0,4 dB de la distància que li toca, i el previst, a menys de 0,6 dB
del de debò.

**El GATE de partida** (`gateFor`, per als AUTOAJUST i la finestra Processa els canals): el GATE de la WING amb una recepta per instrument (`gateRecipe`:
porta, "GATE", per al bombo, la caixa i els toms; expansor 1:2 o 1:3 per a la resta; RANGE, atac, hold, alliberament i
a quina fracció de la distància va el llindar). Els cops: `peakLevel`. La sang (el que sent el micro quan el seu
instrument calla): `quietPeak`, el pic de cada mil·lisegon dels moments que no són forts, el 95è percentil (amb menys
de 5 s fluixos, no es mesura: 20 dB per sota dels cops). El llindar, a la fracció de la distància (porta 0,45; expansor
0,25-0,35), com a mínim 3 dB per sobre de la sang i 6 per sota dels cops; amb menys de 9 dB de distància, 3 dB sobre la
sang (`tight`). Sense saber què és (key ""), l'EQ, el COMP i el GATE fan servir receptes genèriques.

`familyColour` (els colors de la paleta de les tires), `kFamilies` i `familyLabel` (el desplegable: Bateria > Caixa...)
i `numbered` (TOM, TOM → TOM 1, TOM 2). Proves: "Escoltar
l'entrada dels canals" (mono amb guany, estèreo, sense anell, esborrar i parar) i "Reconèixer què entra" (les bandes,
els moments forts, les regles, la bateria del concert, els noms; l'espectre fi, el tall on hi ha el bony, el realç que
no es fa si ja sobresurt, els límits; el TRIM i el COMP: un to constant, el charles sense comprimir, sense tocar el TRIM, el TRIM
que no hi arriba, i la simulació contra el compressor de debò del motor amb un so de cops forts i fluixos: veu, baix i
bombo, els pics entren al NIVELL i en surten igual, ±0,5 dB; el GATE: cops i sang, sense moments fluixos, la veu
com a expansor; les receptes genèriques). Amb el classificador de debò: `"Console Lab Mixer Motor" --recon-test`.

## La mescla automàtica (AutoMix.h)

**Al motor:** `Engine::setPreListen (ids, mixId)`, com `setListen` però en uns altres anells, dos per tira: el so
d'abans del fader (`TapPre`: després del processat i els inserts, abans del mute i el fader; `reg.pre`, `preRing (id)`)
i, al costat, l'entrada (`TapInput`, el que veu la porta; `reg.preIn`, `preInRing (id)`), de 32 K mostres; i un per a
l'entrada del main `mixId` (`TapInput`: la suma del que hi arriba, abans del seu processat; `reg.mix`, `mixRing()`).
Tots es fan alhora: quan canvien les tires (l'ordre no hi compta) o el main, o amb `restartPreListen()`, el registre els
oblida i el pla següent els fa tots de nou. Així la mostra k de qualsevol és del mateix moment que la k de qualsevol
altre, mentre no se'n perdi cap (`dropped`: llavors l'app els torna a fer). `preDelay (id)`: quantes mostres després
arriba al main el so d'abans del fader de la tira (`arr[main] - tapT (tira, TapPre)`, el mateix per tots els camins:
la latència es compensa; -1: no se sap). Poden anar a la vegada que els de l'escolta. L'app (`src/MotorSession.h`,
`pumpAutoMix`, ~10 per segon) els llegeix tots junts (tantes mostres de cadascun: el mínim de `available`), els d'abans
del fader i l'entrada a un `automix::Meter` per canal, i tots plegats amb el main a `automix::MixFit`.

**`Meter`:** el volum ponderat K (BS.1770: `KFilter`, la prestatgeria d'aguts i el passa-alt, a qualsevol fs; en
estèreo, la suma de l'energia dels dos) del so d'abans del fader, en blocs de 100 ms i moments de 400 ms (LUFS), amb
el pic de l'entrada de cada moment (dBFS). Guarda els dels últims 20 s. `level (gateThr)`: un moment compta si el pic
de l'entrada arriba al llindar de la porta del canal (`gate/thr`, encara que sigui apagada: com la porta, que compara
el seu envolupant de pic amb el llindar) i passa de -60 LUFS; el volum, la mitjana en energia dels que compten, i quina
part dels últims 20 s ha sonat (`playing`). Un micro que només sent la sang (per sota del llindar) no sona.

**`step`:** amb cada canal (`Chan`: si es mescla, el volum, el fader, el `mixTarget` del seu instrument, el retoc a mà
i on era: `home`), on hauria d'anar cada fader: `target - lufs + k0 + offset`, amb `k0` la referència: la que es dona
(`fixedK`) o, si no, la mitjana de `(fader - offset) - (target - lufs)` (així la mitjana dels canvis és zero: el volum
de la mescla no canvia). L'app la calcula així els primers 30 s (`kAutoWarmSecs`) i després la fixa (`autoK`): cada
canal només es mou pels seus canvis (un que sona 3 dB més fort baixa 3 dB, i els altres no es mouen). Dins de
±`range` de `home` i de -60..+10 dB. Cada pas, com a molt `maxMove` (el pas entre la velocitat: 3 s / 20 s = 0,15 dB),
i res a menys de `deadDb` (0,5). Un canal mogut a mà (`rebase`) no compta per a `k0`, para la correcció que feia i el
seu retoc passa a ser el que el deixa on és (es guarda: després es mou mantenint-lo). A l'app: es mesclen els canals que no són en mute ni tancats (≤ -60 dB) i han sonat `kMinPlaying` (una
quarta part) dels últims 20 s; un fader que no és on el va deixar és que l'han mogut (`rebase`, i `home` passa a ser
aquell); un canal que s'obre torna a començar. L'instrument: el triat; si no, `recon::keyFromName` (el nom de la tira,
sense el número ni majúscules); si no, el reconegut. Els moviments no fan passos de desfer (si no n'hi ha cap a mig fer, la
base del desfer passa a ser l'escena amb el moviment).

**`MixFit`:** com és cada canal dins la mescla. L'entrada del main és la suma del so d'abans del fader de cada canal,
cadascun amb el seu guany (el fader, el pan, els envios, els busos i el que hi facin): amb el so de cada canal alineat
(`preDelay`), es troba el de tots alhora per mínims quadrats (les equacions normals de cada costat, L i R, amb Cholesky
i un pèl de cresta, 1e-6 de la diagonal), ponderat K, en blocs de 0,2 s. Tots alhora: el que dos canals comparteixen
(la sang, dos micros del mateix bombo) no els confon (amb un de sol, la sang d'un altre canal li sumaria). Un canal
mono fa la mateixa fila als dos costats (el que és de dos canals mono, es calcula una vegada); un d'estèreo, L a L i R
a R. El guany d'un canal: la suma dels dos costats (`a² · energia`) entre la seva energia (dB); sense el fader, el camí
(`path`: 0 dB, directe amb el pan al centre, llei de potència constant; -6, per un bus a -6; molt avall, no hi arriba).
Per canal, les últimes 15 estimacions (`kKeep`; només dels blocs on el canal passa de -70 LUFS i no és en mute ni
tancat) i la mediana. El que no és de cap canal (la cua d'una reverb, el que fa un compressor de bus que no és un
guany) es queda fora (el residu). Costa ~2 % d'un nucli amb 32 canals (al fil de missatges). `forget (id)`: el torna a
mesurar. A l'app: el volum de cada canal per a `step` és el seu més el camí (si encara no se sap, 0); un camí per
sota de -40 dB (`kAutoAwayDb`): no arriba al main, no es mescla (estat 3). `autoRoute`: per on arriba cada canal al main
(el seu pan i els seus envios, i el fader, el mute, el pan, el TRIM, el mode i els envios de les tires per on passa; i
el TRIM del main; el processat no); si canvia, `forget`, s'espera que se'n tornin a tenir 3 estimacions sense moure'l i
llavors `rebase`: el canvi és un retoc (com moure el fader del canal).

**La veu dins la banda (`MixFit::voice`):** els canals que l'app marca com a veu principal (`Src::voice`:
`automix::isVoice`, vox o speech) guarden, a més, el seu so a 1-4 kHz (`BandPass`: un passa-alt a 1 kHz i un passa-baix
a 4 kHz, de 2n ordre, Butterworth, després de la ponderació K; el main igual) i el pic de la seva entrada a trossos de
256 mostres (`Src::inL`, `inR`; amb el mateix retard). A cada bloc, les veus que canten (el pic de l'entrada a la
finestra arriba al llindar de la porta, `Src::thr`) i no són en mute: la seva suma al main (cada una amb el guany que
s'ha trobat al bloc, per costat) contra la resta del main (el main menys aquesta suma), a 1-4 kHz: `10·log10 (Ev / Er)`.
Les últimes 25 (`kVoiceKeep`, 5 s cantant) i la mediana; `blocks`, quants se n'han fet (si n'hi ha de nous, ha cantat).
A l'app (`autoMixStep`): passats els 30 s de la referència, si la veu ha cantat des de l'últim pas i la mediana és a
més d'1 dB (`kAutoVoiceDead`) per sota del marge (`autoVoiceMargin`, el control l'envia: `recon::voiceOverBand` del
perfil o el que s'hi triï), `autoDuck` baixa un pas (el mateix que els faders: `maxMove`), fins a -6 dB (`kAutoMaxDuck`);
a més d'1 dB per sobre, torna a pujar fins a 0. `autoDuck` se suma al `mixTarget` de tots els canals que no són la veu:
amb la referència fixada, la banda baixa i la veu no es mou. Sense marge (NaN), 0.

Proves: "Escoltar l'entrada dels canals" (també els de la mescla automàtica: el d'abans del fader, sense el fader ni el
mute, i l'entrada al costat, amb les mateixes mostres) i "La mescla automàtica" (1 kHz a 0 dBFS, -3,0 LUFS; estèreo,
+3; el cant i la sang amb la porta per sobre i per sota de la sang; una veu que només sent la banda, no sona; l'entrada
decideix i el volum és el d'abans del fader; el pas: on van, de 0,15 en 0,15, el marge, el mig dB, els retocs, la
referència fixada; l'instrument pel nom; MixFit: el camí de cada canal amb retards, sang compartida, un d'estèreo,
un que no hi arriba i una reverb al main; la veu dins la banda, +3,1 dB, i res mentre no canta; el marge per perfil) i "La mescla automàtica dins el main" (el motor: el retard de cada canal fins
al main amb un insert de 100 mostres, els anells llegits junts, un canal per un bus a -6 amb el fader a -3: camí -6;
un que no va al main; els anells es tornen a fer tots alhora). Al motor: `"Console Lab Mixer Motor" --automix-test`.

## Fils

- **Fil de missatges:** `Model` → `state()` → `Engine::publish()` fa un pla nou (ordre, nivells, retards, objectes de
  cada tira) i el deixa al fil d'àudio sense bloquejar. `collect()` esborra els plans vells. Els objectes de cada tira
  (filtres, envolupants) es conserven entre plans: el processat només es torna a configurar si canvia (`sig`: tot
  menys els envios, el nom, el color, el fader, el pan, el mute, els inserts i el DELAY).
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
- **Fils actius** (`TaskPool::setActive`): en automàtic, l'app en posa segons el que costa de debò cada tira. El fil
  d'àudio mesura cada `runStrip` (sense la reconfiguració) i en guarda la mitjana a `Meters::cost` (ns per mostra;
  cada tira l'escriu només ella). `Engine::levelCosts()` ho dona per nivells i `Engine::bestThreads` simula cada
  nivell repartit com ho fa `TaskPool` (cada fil agafa la tira següent) amb 0, 1, 2… fils de més, sumant-hi
  `kThreadNs` (4 us) per fil de més i nivell, i tria el mínim que queda a menys d'un 10 % del millor temps. Una tira
  molt cara va sola en un fil (no serveix de res posar-n'hi més). Sense res mesurat (la targeta no sona), com abans:
  `parallelWork` (una tira = 1, un plugin = 4 més; un fil per cada 8). L'app ho recalcula cada ~0,5 s i a cada pla:
  puja de seguida, baixa quan fa ~2 s que en sobren. Amb buffers petits, cada nivell del graf espera el fil més lent:
  un fil de més és una ocasió més que el sistema el desperti tard. Els fils giren esperant feina el 35 % del període
  (`setSpin`, fins a 300 us) i després dormen. Quan el bloc s'ha acabat i fins al següent falta més del que girarien,
  l'app els envia a dormir de seguida (`TaskPool::rest`): girar fins a l'últim moment per dormir igualment era CPU de
  temps real llençada (a 96 kHz / 64, gairebé un nucli ràpid entre els 3 fils). `refreshThreads` torna a cridar `onSetup` a cada fil: l'app hi posa
  el temps real (`THREAD_TIME_CONSTRAINT_POLICY` amb el període de la targeta) i l'uneix al workgroup de la targeta
  (a Windows: MMCSS, "Pro Audio", `src/WinRealtime.cpp`; no hi ha workgroup).
  Mesurat (96 kHz / 64, una escena de 22 tires amb 4 plugins): el pitjor bloc passa de 50-230 % (8 fils normals) a
  30-45 %.
- **Per al registre de talls** (l'app: `src/TallsLog.h`): `TaskPool::takeWaitNs()` diu quanta estona el fil d'àudio ha
  esperat els altres fils (quan ja no quedava res per agafar) i `Engine::takeSlowest()` la tira que més ha trigat
  (amb la reconfiguració). Totes dues es buiden a cada bloc, al fil d'àudio.

## Un motor, diversos controls (Sync.h)

El so és a l'app del motor i la interfície a l'app del control (`src/`): el motor té el xou de debò i cada control en
té una còpia (un altre `Model`), que les pàgines llegeixen i escriuen com sempre. Es passen els **canvis**:

- **Una op** és un vector JSON: `[ "s", camí, valor ]` (posa), `[ "d", camí ]` (treu la clau), `[ "a", camí, on,
  quants, [nous] ]` (a un vector: treu i posa elements) i `[ "o", camí, clau, [ordre], [nous], [trets] ]` (a un vector
  amb clau). El camí: claus, posicions i elements per la clau (`"#id:12"`); el primer segment diu l'arbre: `"r"` (el xou,
  `Model::tree()`), `"s"` (les escenes, `show()`) o `"t"` (l'estat del motor: `Tree`). Els solos i el monitor no hi
  van: són de cada control (el control els diu al motor a part, `"mon"`: `src/MotorServer.h`).
- **Vectors amb clau:** els d'objectes que tenen, tots, un valor diferent a `id` (les tires), `uid` (els inserts), `to`
  (els envios) o `phys` (les sortides). Es diuen per la clau, no per la posició: si dos controls n'afegeixen o en treuen
  alhora, cadascun toca el seu. L'`"o"` porta els nous sencers i els trets; un element que algú ha posat mentrestant es
  queda on era, i un que algú ha tret no torna.
- **`diff (a, b, arbre)`** recorre els dos arbres (sense memòria nova pel camí: punters) i fa les ops; **`apply`** les
  aplica. Moure un fader: ~40 bytes; comparar un xou de 144 tires i 20 escenes, ~0,15 ms (les escenes, només si
  `showVersion` ha canviat).
- **`Mirror`**: el model i la base (el que ja sap l'altre costat). `take()` treu els canvis (l'arrel si `version()` ha
  canviat; `force`, també els que no compten: l'estat dels plugins), `applyOp` / `settle` hi posen els de l'altre costat
  (`Model::remoteChanged`; i `setSoloed`, perquè els solos d'aquí de les tires que ja no hi són surtin). `full()` /
  `setFull()`: el xou sencer.
- **`Hub`** (el motor) mana: aplica les ops de cada control en l'ordre que arriben i les reenvia als altres; al que les
  ha enviat li diu fins on (ack). Els canvis del motor (una escena, desfer, l'estat dels plugins) surten del seu
  `local()`.
- **`Control`** aplica de seguida el que fa i ho envia (`outgoing`). A part guarda el que el motor ja ha confirmat (el
  que arriba del motor i les seves ops quan arriba l'ack). Si arriba un canvi d'un altre mentre té ops per confirmar,
  el model es refà: el confirmat i, a sobre, les seves ops en ordre (el que farà el motor quan les rebi). Així tots
  acaben exactament igual que el motor, també amb canvis d'estructura alhora.
- `digest()`: un resum del xou (sense l'ordre de les claus), per comparar dos costats.

Al `Model`: `tree()` (l'arrel, per escriure-hi el que arriba), `remoteChanged (escenes)`, `setSoloed`, `soloVersion()`
i `showVersion()` (puja amb `touchShow`, `load` i `newScene`).

Proves: "Un motor, diversos controls (Sync.h)": 400 canvis a l'atzar (tires noves, esborrades i mogudes, EQ, envios,
inserts, escenes; i solos i monitor, que no hi passen) passats per text a un altre model; un motor i dos controls, 3.000 passos canviant tots tres
alhora (també el mateix fader) amb els missatges en camí: acaben igual; el mateix valor des de dos controls (guanya
l'últim al motor). La resta (la xarxa, les ordres, els mesuradors) és a `"Console Lab Mixer" --link-test`.

## Desfer

`snapshot()` torna el xou sencer en JSON compacte, menys les escenes, i `restore (text)` hi torna (com `load`, però es
queden els solos de les tires que encara hi són i les escenes d'ara). La història és del motor (`motor::Session`: `undo`, `redo`, `watchHistory`; els controls la demanen): cada pas
és una foto, i els canvis seguits en fan un de sol (es tanca quan fa 0,4 s que no canvia res i no hi ha cap botó del
ratolí premut). Un plugin tret guarda el seu últim estat (`PluginRack::closedStates`) perquè desfer el torni igual.

## GANGS

`"gangs": [ { "name", "color", "on", "strips": [ ids ], "mods": [ "fader", ... ] } ]` a l'arrel del xou (no és a les
tires: `sig` i el motor no en saben res; les escenes no el toquen). API: `gangCount`, `addGang`, `removeGang`,
`gangStrips` / `setGangStrips` (una tira només és d'un gang: posar-la en un la treu de l'altre; `removeStrip` la treu),
`gangMods` / `setGangMods` (`kGangMods`: tots menys `ModName`), `gangOn`, `gangOf (id)`.

Ho fan `setNum`, `setFlag` i `setText` (i `setDynModel`): després d'escriure el valor, `forGang` el porta a les altres
tires del gang si el gang és encès i el valor és d'un dels seus mòduls (`modOfPath`: trim / inv / lc / hc → ENTRADA,
sends / mode → ENVIAMENTS...). `gangPath` diu on és el mateix valor a l'altra tira, o res: l'envio al mateix destí
(una altra posició), la mateixa banda de l'EQ, el mateix model de GATE / COMP (l'ON, sempre), el mateix insert
(`type`, `mdl` i `name` iguals) a la mateixa posició; el `mode` només als busos. Els números es mouen segons `lawOf`:
`Fader` (fdr i el `lvl` dels envios: la diferència en recorregut de fader, `m32::map::dbToFader`; a baix, -144),
`Ratio` (freqüències i Q: en proporció) o `Add` (la diferència), dins del rang (el de la interfície; el dels models de
dinàmica i dels efectes, de la seva descripció); `Same` (el mateix valor) per a la resta: els discrets (el pendent...)
i els que abans no hi eren. Bools i textos: el mateix valor. `setFlagAlone`: només aquella tira (l'app l'usa per
apagar un insert abans de treure'l). Proves: "GANGS".

## Copiar i enganxar seccions

`copySection` / `pasteSection` (`"gate"`, `"eq"`, `"dyn"`): tota la secció (model, ON, valors). `pasteSection` no
enganxa el que no és vàlid (un model de dinàmica que no existeix, una EQ sense la llista de bandes) i omple els valors
que hi faltin. Un GATE / COMP amb plugin s'enganxa amb un `uid` nou; una EQ d'abans es converteix (`migrateEq`).
L'app la passa pel porta-retalls del Mac en JSON (`consolelab.mixer.section`).

Una tira sencera: `copyStrip` (el JSON de la tira) i `pasteStrip (id, tira, mòduls, newUid)`. Els mòduls es sumen
(`ModInput`, `ModGate`, `ModEq`, `ModDyn`, `ModInserts`, `ModDelay`, `ModSends`, `ModFader`, `ModPan`, `ModMute`, `ModName`;
`ModAll`; `kModOrder`: l'ordre de la interfície). Torna quants n'ha enganxat. Al JSON (l'abast i el SAFE de les
escenes), uns mòduls són una llista de noms (`modsJson` / `modsOf`: `[ "input", "gate", "eq", "dyn", "ins", "delay",
"sends", "fader", "pan", "mute", "name" ]`; `true`: tots; un número: els d'abans, 255 = tots (també el DELAY), amb el
FADER que era fader, pan i mute). Una llista d'abans del DELAY no el porta: aquelles parts no el criden fins que s'hi
encén la columna.
- `ModInput`: trim, inv, lc, hc. L'entrada física i `stereo` no.
- `ModInserts`: substitueix els inserts, cada un amb un `uid` nou (`newUid`), perquè és un altre plugin o efecte amb el
  mateix estat. L'app hi ha copiat abans l'estat dels plugins (`PluginRack::captureStates (model, id)`).
- `ModSends`: substitueix els envios; només els que `canSend` (sense bucles).
- `ModDelay`: dly. `ModFader`: fdr. `ModPan`: pan. `ModMute`: mute. `ModName`: name, color, colorStrong.

L'app la passa pel porta-retalls en JSON (`consolelab.mixer.strip`, amb un `token` per saber si és del mateix
xou), i el diàleg `PasteStripDialog` tria els mòduls i les tires.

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
(`InsertResolver`, des de `Model::state`). Al xou, cada insert porta `uid`, `name`, `maker`, `format`, `desc` (la
`PluginDescription` de JUCE en XML) i `state` (base64). L'estat es copia al xou abans de desar (`Model::setQuiet`:
no compta com a canvi, i no fa reconfigurar la tira). Si el plugin canvia de latència, es fa un pla nou. `"mix"`
(0..100, sense: 100) és el sec / processat; el fa l'app dins del seu `InsertProcessor` (el motor no en sap res), amb
el sec retardat la latència del plugin. És dins de l'objecte del plugin (`"ins/k/mix"`, `"gate/plugin/mix"`): no és a
la signatura. L'ON / OFF de la finestra del plugin és el `"on"` de l'insert o del lloc. Prova:
`"Console Lab Mixer" --plugin-selftest` (els AU d'Apple: so, latència compensada, estat, treure'n un, MIX i ON).

## Escenes

`Scenes.h` (sense JUCE). Les escenes són a `Model::show()`, a part de l'arrel: al fitxer, a `"scenes"` (`load` les en
treu i `save` les hi torna a posar), però no a `snapshot()`, perquè el desfer no les guardi (cada part porta tota la
taula, amb l'estat dels plugins). Canviar-les compta com a canvi (`touchShow`: es desaran) però no fa cap pas de desfer.

```
"scenes": { "list": [ { "name": "Cançó 1", "pc": 0,                 0: el Program Change és la posició
                        "subs": [ { "name": "Intro", "tc": "01:00:00:00",
                                    "scope": { "mods": [ "mute" ], "strips": [ { "id": 9, "mods": [ "mute", "ins" ] } ],
                                               "outs": true, "mon": false, "rec": false },
                                    "snap": { ...la taula (Model::picture), com al fitxer... } } ] } ],
            "chase": "song" | "show" }
```

- **L'abast** (`Model::Scope`): `mods`, els mòduls de totes les tires (també les que es facin després), i `strips`, les
  que en tenen uns altres (`of (id)`). Al JSON només hi van les tires diferents de `mods`. Els abasts d'abans (`"all"`,
  `"strips": [ 3, 5 ]`, `"mods": 255`) es llegeixen. Una sub-escena nova (`addSub`, i la primera d'`addSong`) neix amb
  l'abast buit (`emptyScope`: cap mòdul, ni E/S o gravació); un `Scope` per defecte (`{}`) és tot menys la gravació.
- **Cridar** (`scenes::recall` -> `Model::recall (foto, abast)`): de cada tira de la foto que hi és ara, els mòduls de
  l'abast que no són SAFE (`of (id) & ~safeOf (id)`; els de `pasteStrip`; `ModInput` sense l'entrada física ni `stereo`). Els llocs
  GATE / COMP i els inserts es copien amb el mateix `uid` (és el mateix plugin); torna on són els plugins cridats, i
  l'app hi posa l'estat de la foto (`PluginRack::applyStates`: només si és diferent; dels que s'havien tret, oblida
  l'estat guardat per al desfer). Els envios: primer es buiden tots els de les tires cridades i després es posen els
  que `canSend` (un de vell d'una altra tira no en fa caure cap de bo). E/S (`outs`), MONITOR (`mon`) i GRAVACIÓ
  (`rec`), si són a l'abast i no són SAFE. No es creen ni s'esborren tires.
- **RECALL SAFE**: a la tira, `"safe": true` (sencera) o uns mòduls (`[ "eq", "mute" ]`; `safeMods`, `setSafeMods`;
  `safe` / `setSafe`: sencera o res; no és a `sig`: no la reconfigura); a l'arrel, `"safe": { "mods": [...] }` (els
  mòduls de totes les tires: `globalSafeMods`, `setGlobalSafeMods`) i `"outs"`, `"mon"`, `"rec"` (`globalSafe`,
  `setGlobalSafe`). `safeOf (id)`: els de la tira i els de totes. Una foto no els canvia mai.
- **Timecode**: `cueAt (model, escena, hora, totXou)` torna la part amb l'hora més alta que no passa de l'hora (per
  `Time::key()`: no depèn de la freqüència); `"chase": "song"` només mira l'escena d'ara. El motor (`motor::Session::pollCues`)
  la crida quan canvia (no cada fotograma): així una part cridada a mà mana fins que el timecode arriba a una altra.
- **Ordre**: `sortByTc (model, posicions)` ordena per l'hora les parts de cada escena i, amb `"chase": "show"`, les
  escenes (per la primera hora). Ordre estable; les que no tenen hora van enganxades a la d'abans (les del principi, al
  principi). Les posicions que se li donen (l'actual, la triada, la del timecode) segueixen el seu element. L'app hi
  passa en acabar d'escriure una hora, amb ▲ ▼, en canviar on mira el timecode i en obrir un xou (`motor::Session::sortCues`).
- `next` / `prev` (GO i ANTERIOR, passant de cançó), `songForProgram` (el Program Change: primer el número posat,
  després la posició), `cue ("3.2")` (el MSC).

**Timecode.h**: `LtcReader` (fil d'àudio, sense memòria nova): el signe amb histèresi relativa al pic (es llegeix des
de -40 dBFS i amb la fase girada), el temps entre canvis (llarg: 0; dos de curts: 1), la sincronia (`0xBFFC` amb els
bits en l'ordre que arriben), les xifres BCD; la freqüència surt de les mostres de cada fotograma i del bit de
drop-frame. Publica en un atòmic (`pack`: l'hora, la freqüència i un comptador) el fotograma +1 (en acabar de llegir-lo
ja som al següent). `MtcReader`: els 8 quarts de fotograma en ordre (+2 fotogrames, com diu l'MTC) i el fotograma
sencer. `mscGo`: F0 7F dev 02 fmt 01 [cue] F7. `toFrames` / `fromFrames`: amb el drop-frame (17.982 fotogrames cada 10
minuts). `ltcBits`: els 80 bits d'un fotograma (BCD, drop-frame, bits d'usuari, sincronia) amb el bit de correcció de
polaritat (el 27; a 25 fps, el 59), que fa parells els uns: tots els fotogrames comencen amb el mateix signe.
`LtcWriter` (el generador del plugin `plugins/ltcgen/`; fil d'àudio, sense memòria nova): el so és una funció de la
posició en fotogrames (amb decimals), així que es pot saltar on sigui sense trencar la bifase; `speed` (29,97 DF, i
23,976 / 29,97 ND amb el "pull" de 1000/1001). Cada mostra és la mitjana del senyal ideal en els últims 31,25 µs (o
una mostra): pujada de 25 µs (10-90 %) i sense aliàsing. Proves: l'LTC generat (`ltcSignal`, quadrat pur) a 24, 25,
29,97 DF i 30, amb brossa, a -40 dBFS i girat; `LtcWriter` a les sis velocitats (44,1, 48 i 96 kHz), amb salts
endavant i enrere, la polaritat i el flanc; l'MTC; el MSC; tot el dia de fotogrames a les quatre freqüències; i a
l'app, `--scene-test`.

## Pendent

- Els efectes de la M32 (`m32::fxTypes()`) als inserts (ara hi ha els de la WING).
