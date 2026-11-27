# fxkit — els efectes de Console Lab com si fossin plugins

Cada efecte (els 63 del rack de la WING i els circuits de fxkit, ara la PSA-1 (circuit): reverbs, delays, modulació, pitch, excitadors, subharmònics, amplificadors,
EQ, dinàmica, channel strips) es fa servir com un plugin, sense ser-ho: té una **descripció**, un **estat**, una
**unitat que sona**, uns **mesuradors** i un **editor**. Qualsevol mesclador el connecta igual. És **compartit** entre
M32Emu (Console Lab) i el Console Lab Mixer: el mateix codi fa sonar i dibuixa cada efecte als dos llocs.

| Fitxer | Què és | Depèn de |
|---|---|---|
| `FxUnit.h` | Descripció (`Info`, `Param`, `catalog()`, `find()`), estat (`defaultState`, `configOf`), la unitat (`Unit`) i els mesuradors (`Meters`). Sense JUCE | `core/` |
| `ui/FxGraphics.h` | La pantalla de cada família (cua de reverb, repeticions, LFO, corba d'EQ, dinàmica, amplificador, pitch, Combinator), el color de cada família i una unitat de rack (`wingfx::display`, `lookOf`, `rackUnit`) | JUCE, `core/`, `M32LookAndFeel.h` |
| `ui/FxEditor.h` | L'editor (`fxkit::ui::FxEditor`) i una finestra (`FxWindow`), lligats a l'amfitrió per un `Binding` | el mateix |
| `circuits/` | Efectes fets a partir de l'esquema: la PSA-1 (circuit), `PSA1-C`, i el mateix circuit ajustat a l'AP SansAmp Rack, que fa sonar el RACKAMP. Els circuits de dinàmica (LA-2A, 1176, Transient Designer) també hi són com a efectes. Vegeu `circuits/README.md` | res (C++ pur) |
| `dyn/` | Models dels llocs GATE i COMP que fa sonar fxkit (no el `NativeChain` del nucli): el Wave Designer (WAVE, calibrat amb el Smack Attack) i el Transient Designer (circuit) (SPLTD-C). Vegeu `dyn/README.md` | `core/wingdyn/` |
| `PER_A_M32EMU.md` | Les instruccions per posar-ho a M32Emu | |

`M32LookAndFeel.h` el busca pel camí d'includes: els dos projectes en tenen la mateixa còpia (`ui/` aquí, `plugin/` a
M32Emu).

## Com un plugin

| Plugin (VST3 / AU) | fxkit |
|---|---|
| la descripció (nom, fabricant, paràmetres) | `fxkit::find ("HALL")`: `code`, `name`, `family`, `params` (clau, nom, rang, unitats, tipus: número, ON/OFF, opcions, número-o-opció), `emulated` |
| l'estat (`getStateInformation`) | JSON, com a la memòria de la WING: `{ "mdl": "HALL", "fxmix": 100, "decay": 1.6, ... }`. Un de nou: `fxkit::defaultState (codi)` |
| `prepareToPlay` | `fxkit::Unit u (freqüència)`: tota la memòria es reserva aquí |
| `processBlock` | `u.process (L, R, n)` al fil d'àudio, en el lloc. `R = nullptr`: mono (rep el mateix als dos costats i en torna la mitjana). Qualsevol `n` (internament, trossos de 256) |
| canviar paràmetres | `u.setState (json)` o `u.setConfig (wing::Fx)` al fil de missatges. El fil d'àudio ho copia a l'inici del bloc sense esperar mai (si algú ho està escrivint, al bloc següent) |
| `getLatencySamples` | `u.latency()`: 0 a tots, menys el RACKAMP, la PSA-1 (circuit) i el 1176 (circuit) (31 mostres a 48 kHz) |
| mesuradors | `u.meters`: `inL / inR`, `outL / outR` (100 % processat), `gr` (dB), `bandLvl / bandGr` (Combinator). `Meters::take` els llegeix i els posa a zero |
| `createEditor` | `fxkit::ui::FxEditor (binding)` o `fxkit::ui::FxWindow (títol, binding, enTancar)` |

El MIX (`fxmix`, 0-100 %) barreja el sec i el processat dins de la unitat. El SOLO d'una banda del Combinator és de la
unitat (`setSolo`, `getSolo`): és per escoltar i no es desa, com a la WING.

## Connectar-lo a un mesclador

L'amfitrió ha de fer tres coses:

1. **Desar l'estat.** On vulgui, en JSON (al mesclador, dins de l'insert de l'escena; a M32Emu, a `fx/N` de la memòria).
2. **Fer-lo sonar.** Una `Unit` per efecte. Quan l'estat canvia, `setState` (o `setConfig`) al fil de missatges. Al fil
   d'àudio, `process` on toqui (un insert, en el lloc). Si canvia la freqüència de mostreig, una `Unit` nova.
3. **Donar un `Binding` a l'editor** (`ui/FxEditor.h`):

| Camp | Obligatori | Què fa |
|---|---|---|
| `state` | sí | torna el JSON de l'efecte (`nullptr`: ja no hi és; l'editor crida `onGone`) |
| `set (clau, valor)` | sí | canvia un valor (`fxmix` o una clau del model); l'amfitrió el desa i fa que soni |
| `setModel (codi)` | no | canviar de model (si no hi és, no surt el desplegable) |
| `showModel (Info)` | no | quins models surten al desplegable (si no hi és, tots; el que hi ha, sempre). El mesclador hi posa `mixer::shown::fx` |
| `unit` | no | la `Unit` que sona: mesuradors a la pantalla i SOLO del Combinator |
| `where` | no | on és, per a la capçalera ("INSERT 2 · Veu") |
| `isOn`, `setOn` | no | el botó ON de l'insert |

L'editor mira l'estat 30 vegades per segon: si l'ha canviat algú altre (una escena, OSC, una altra finestra), els
controls i la pantalla el segueixen.

Exemple: `fxBinding` a `src/MixerMain.cpp` del mesclador (l'insert es busca pel `uid`, perquè l'ordre pot canviar).

## Qui en té la font

Fins que M32Emu l'adopti (`PER_A_M32EMU.md`), la font és al **Console Lab Mixer**. Després, com `core/`, la font serà a
**M32Emu** i el mesclador en tindrà una còpia (`tools/nucli.txt`, `tools/actualitza_nucli.sh`). Un canvi a fxkit es fa al
projecte que en té la font i es porta a l'altre.

## Proves

`mixer_tests` ("fxkit: cada efecte com un plugin"): el catàleg (63 efectes, àlies, les 31 bandes del GEQ), l'estat per
defecte de tots (els que s'emulen sonen, no hi falta cap clau), la unitat (un ST-DL a 10 ms en un bloc de 2000 mostres,
mono, mesuradors), el SOLO del Combinator i canviar de model un insert. Captures de l'editor: `"Console Lab Mixer"
--shot carpeta` (`mixer_efecte*.png`: HALL, ST-DL, C5-CMB, GEQ, EVEN, RACKAMP, CHORUS).

## Pendent

- Els efectes de la M32 (`m32::fxTypes()`, els 8 del rack de la M32, `plugin/FxView.cpp` de M32Emu) també com a
  unitats de fxkit: el mesclador els tindria als inserts sense fer res més.
- Els paràmetres número-o-opció (`HybridKnob`) ja funcionen, però ara cap efecte no en té cap a `params` (els que hi
  ha, a `extra`: EVEN LIM / COMP REC, BUS COMP RELEASE).
