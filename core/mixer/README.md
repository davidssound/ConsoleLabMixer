# core/mixer — el nucli del Console Lab Mixer

Un mesclador independent de les taules: tantes tires com calgui, encaminament lliure i (aviat) plugins externs.
Sense JUCE: es prova amb `mixer_tests` (des de `tests/`). Fa servir el nucli copiat de M32Emu (`core/`).

| Fitxer | Què fa |
|---|---|
| `MixerState.h` | L'estat que fa servir el motor: `StripCfg` (una tira), `SendCfg`, `OutCfg`, `MixState`; `InsertProcessor` (la interfície dels plugins, que allotja l'app) |
| `MixerModel.h` | L'escena en JSON (`.clmix`) i els canvis: crear i esborrar tires, valors per camí (`"gate/thr"`, `"eq/bands/2/g"`, `"sends/0/lvl"`), envios sense bucles (`canSend`), sortides físiques, `state()` |
| `MixerEngine.h` | El so: el pla (ordre i nivells del graf, retards), el processat de cada tira i el pas del pla al fil d'àudio |
| `TaskPool.h` | Reparteix les tires d'un nivell entre fils (els nuclis), sense memòria nova ni bloquejos al fil d'àudio |

## Les tires

Totes iguals: **canal**, **bus**, **matriu** i **main** només canvien els valors de quan es creen (un canal agafa la
primera entrada física lliure i envia al primer main; un bus envia al main; un main nou surt per les sortides 1-2 si són
lliures) i com es mostren. Qualsevol tira pot tenir entrades físiques i rebre envios.

Cada tira: entrades (físiques i envios) → guany i fase → LO CUT / HI CUT → **GATE** → **EQ** (fins a 8 bandes, les de la
M32: LCUT, LSHV, PEQ, VEQ, HSHV, HCUT) → **COMP** → inserts → *pre* → mute, fader, pan → *post* (sempre L/R).

Els llocs GATE i COMP fan servir el processador propi de la WING (`wing::Engine::NativeChain`): qualsevol dels 32 models
de `wingdyn/` o un circuit de Console Lab (LA-2A i 1176), amb les mateixes claus que a la WING.

## Envios (graf lliure)

Un envio va d'una tira a una altra, amb nivell, pan, ON i presa: **in** (després del guany d'entrada), **pre**
(abans del fader) o **post**. Es pot enviar de qualsevol tira a qualsevol altra mentre no faci un bucle: el model no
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
Les sortides físiques s'alineen al senyal que arriba més tard (`Engine::latency()`).

## Fils

- **Fil de missatges:** `Model` → `state()` → `Engine::publish()` fa un pla nou (ordre, nivells, retards, objectes de
  cada tira) i el deixa al fil d'àudio sense bloquejar. `collect()` esborra els plans vells. Els objectes de cada tira
  (filtres, envolupants) es conserven entre plans: el processat només es torna a configurar si canvia (`sig`: tot
  menys els envios, el nom, el color, el fader, el pan i el mute).
- Tot el que fa servir el fil d'àudio (objectes de les tires, envios, retards de compensació, plugins) el pla ho guarda
  amb `shared_ptr`: si el registre en fa un de nou o el treu, el vell viu fins que el pla es retira i s'esborra a
  `collect()`. Res de punters crus al pla (prova: "canvis de latència i d'envios retardats mentre sona").
- **Fil d'àudio:** pren el pla nou a l'inici del bloc i fa els nivells del graf l'un darrere l'altre. Les tires d'un
  nivell no depenen l'una de l'altra i es fan en paral·lel: cada tira **llegeix** el que li arriba de les seves fonts i
  només escriu els seus buffers. Surt igual bit a bit que en sèrie (prova).
- Rendiment (Apple Silicon, 128 canals amb GATE i COMP, 16 busos, 96 kHz, buffer 512): ~50 % en un fil, ~12 % amb 8.

## Plugins (inserts)

L'app (`src/PluginRack.h`) obre els plugins VST3 / AU i els dona al motor com a `InsertProcessor`
(`InsertResolver`, des de `Model::state`). A l'escena, cada insert porta `uid`, `name`, `maker`, `format`, `desc` (la
`PluginDescription` de JUCE en XML) i `state` (base64). L'estat es copia a l'escena abans de desar (`Model::setQuiet`:
no compta com a canvi, i no fa reconfigurar la tira). Si el plugin canvia de latència, es fa un pla nou. Prova:
`"Console Lab Mixer" --plugin-selftest` (els AU d'Apple: so, latència compensada, estat, treure'n un).

## Pendent

- Efectes nostres (els de la WING i la M32) com a inserts.
- Unir els fils de les tires al *workgroup* d'àudio del Mac (ara tenen la prioritat `USER_INTERACTIVE`).
