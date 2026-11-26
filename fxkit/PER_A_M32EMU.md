# fxkit a M32Emu: instruccions

Per a qui treballi a M32Emu (Claude Code o el David). L'objectiu és que M32Emu i el Console Lab Mixer facin servir **el
mateix codi** per a cada efecte: el so, la pantalla i la finestra. Llegeix primer `fxkit/README.md`.

Ara, cada efecte de la WING està fet dues vegades:

| | M32Emu | Mesclador (abans de fxkit) |
|---|---|---|
| so | `WingEngine::runInsert` (amb `fx[]`, `native[]`, `cmb[]`) | `mixer::FxInsert` (una còpia del mateix) |
| pantalla | `app/WingFxGraphics.h` | cap (només controls) |
| finestra | `WingFxPage` (`app/WingView.cpp`) | `FxEditor` propi (`src/MixerMain.cpp`) |

Al mesclador ja està fet:
- `fxkit/FxUnit.h` (la unitat, copiada de `runInsert`);
- `fxkit/ui/FxGraphics.h` (és `app/WingFxGraphics.h`);
- `fxkit/ui/FxEditor.h` (el frontal de `WingFxPage`).

Falta que M32Emu el faci servir.

**Regla d'or: el so de M32Emu no ha de canviar ni un bit.** `fxkit::Unit::run` és el mateix codi que
`WingEngine::runInsert`, amb els mateixos objectes (`m32::FxProcessor`, `NativeChain`, `Combinator5`).

## 1. Copiar fxkit

```
cp -R ../ConsoleLabMixer/fxkit fxkit
```

Ha de quedar a l'arrel, al costat de `core/`: `FxUnit.h` inclou `../core/...`.

`ui/FxGraphics.h` i `ui/FxEditor.h` inclouen `M32LookAndFeel.h` pel camí d'includes. El `M32Live` (Console Lab) ja té
`plugin` al camí (`target_include_directories (M32Live PRIVATE core plugin app)`). El fitxer és idèntic al del mesclador.

No cal tocar el CMakeLists: fxkit només són capçaleres.

## 2. NativeChain a un fitxer propi

Ara `wing::Engine::NativeChain` és dins de `core/WingEngine.h` (línies ~288-520). `fxkit/FxUnit.h` l'inclou des d'allà.
Però, al pas 3, `WingEngine.h` haurà d'incloure `FxUnit.h`, i les dues inclusions farien un cercle.

1. Mou el `struct NativeChain` (i el que faci servir que només sigui seu) a `core/NativeChain.h`, a `namespace wing`.
2. A `class Engine`, deixa-hi `using NativeChain = wing::NativeChain;`. Així `wing::Engine::NativeChain` continua
   funcionant per a tothom: proves, FxProbe, `wingdyn` i el mesclador.
3. A `fxkit/FxUnit.h`:
   - canvia `#include "../core/WingEngine.h"` per `#include "../core/NativeChain.h"`;
   - canvia `wing::Engine::NativeChain nat;` per `wing::NativeChain nat;`;
   - treu el comentari que apunta aquí.

`FxUnit.h` ja té el seu `dbGain` i no fa servir res més de `WingEngine.h`.

Passa `m32_core_tests`, `wing_fx_verify` i `wing_fx_behaviour` (han de sortir igual que abans).

## 3. El so: una `fxkit::Unit` per lloc del rack

A `core/WingEngine.h`:

1. `#include "../fxkit/FxUnit.h"`.
2. Canvia `fx` (FxProcessor), `native` i `cmb` (els tres `std::array<..., kFx>`) per:
   ```cpp
   std::array<std::unique_ptr<fxkit::Unit>, kFx> units;
   ```
3. A `prepare`, crea'n les 16 amb la freqüència: `u = std::make_unique<fxkit::Unit> (fs);`. Treu els `prepare` de `fx`
   i `cmb`.
4. A `configure()`, que ja és al fil d'àudio quan arriba un `mix` nou, canvia les dues línies de `native[f].configure` /
   `cmb[f].configure` per:
   ```cpp
   for (int f = 0; f < kFx; ++f) units[(size_t) f]->applyNow (mix.fx[(size_t) f]);
   ```
   `applyNow` és per a aquest cas: la configuració ja és al fil d'àudio. No facis servir `setConfig` aquí: és per al fil
   de missatges i es podria esperar.

   **Els circuits de fxkit:** models a part del catàleg de fxkit, que la WING no té, amb les claus del model de la WING
   del mateix aparell:
   - `PSA1-C`: les del RACKAMP, sense `cab`;
   - `LA2A-C`, `1176-C` i `SPLTD-C`: els circuits dels llocs de dinàmica, com a efectes.

   A més, **el RACKAMP sona amb el circuit de la PSA-1 ajustat a l'AP SansAmp Rack**. El GTR de
   `core/wingfx/amp/RackAmp.h` ja no sona: només es fa servir per a la pantalla. Perquè tot això soni, `mix.fx[f]`
   s'ha d'omplir amb `fxkit::configOf (json de fx/N)`, no amb `wing::detail::fxOf`: `configOf` hi posa la marca del
   circuit (`fxkit::circuitOf`). On es fa el `MixState` (al fil de missatges), canvia la crida. Si allà no es
   pot incloure `fxkit/FxUnit.h`, fes-ho al `WingEngine` en rebre el `mix`, no al fil d'àudio: `configOf` fa servir
   `std::string`.

   A la memòria (.snap), com el LA-2A (circuit) als llocs de dinàmica: es desa com el model de la WING (`RACKAMP`, amb
   els seus valors i `cab` a true) i una marca nostra fora d'`ae_data` (p. ex. `"consolelab": { "fx": { "3": "PSA1-C" } }`).
   La marca només val si el lloc encara té el RACKAMP. És la mateixa idea que `Model::setLabModel` / `labModel`.
   El desplegable de models de la pàgina d'efectes (fxkit) ja el mostra després del RACKAMP.
5. `runInsert`: deixa'n la comprovació del principi (`ins.on`, `fxUsed`, `type < 0`) i canvia tota la resta per:
   ```cpp
   units[k]->process (a, b, len);
   ```
   `b = nullptr` és mono, com ara. La unitat fa el MIX (`fxmix`), els mesuradors i el `outDb`.

   **Latència:** `units[k]->latency()` ja no és sempre 0. El RACKAMP, la PSA-1 (circuit) i el 1176 (circuit) tenen el
   retard del seu canvi de freqüència: 31 mostres a 48 kHz (la PSA-1, 63 a 96 kHz). El sec del MIX ja va retardat dins la unitat. Un insert del canal amb
   la PSA-1 (circuit) arriba 0,65 ms tard; si M32Emu no compensa la latència dels inserts, es pot deixar així o
   compensar-la.
6. Els mesuradors:
   - `fxInPeakL/R`, `fxOutPeakL/R`, `fxGr`, `cmbLevel` i `cmbGr` passen a ser els de la unitat:
     `units[k]->meters.inL`, `.outL`, `.gr`, `.bandLvl[b]` i `.bandGr[b]`. Es llegeixen amb `fxkit::Meters::take`.
   - `fxPeak` (el mesurador del rack) era el pic del so processat i barrejat en mono. El més semblant és
     `max (outL, outR)`. Si vols el mateix número exacte, calcula'l encara a `runInsert`, després de `process`.
   - Dona accés a les unitats a la interfície: `fxkit::Unit* unit (int f)`.
7. El SOLO del Combinator: ara és de la unitat (`Unit::setSolo`, `getSolo`) i no es desa, com abans.
   - Treu `fxSoloBand`, `fxSolo` i `setFxSolo` de `WingModel.h`, i la línia `m.fx[f].cmb.solo = fxSoloBand[f]`.
   - `applyNow` no fa cas del `cmb.solo` de la configuració.

**Comprova que el so no ha canviat.** Passa `wing_fx_verify` (els mateixos 8 "SENSE EFECTE") i `wing_fx_behaviour`
(0 fallades). Si pots, fes sonar la memòria del David (`wing_actual.snap`) abans i després i compara la sortida: ha de
ser igual bit a bit.

## 4. La finestra: `WingFxPage` amb `fxkit::ui::FxEditor`

A `app/WingView.cpp`:

1. `#include "../fxkit/ui/FxEditor.h"`, en lloc de `WingFxGraphics.h`, i **esborra `app/WingFxGraphics.h`**. La còpia
   bona és `fxkit/ui/FxGraphics.h`, amb el mateix `namespace wingfx`: `rackUnit`, `lookOf`, `display`...
2. `WingFxPage` es queda el **rack** de l'esquerra: `unitRect`, `rackUnit`, `insertedAt`, triar el lloc amb un clic.
3. Tot el **frontal** passa a ser un `fxkit::ui::FxEditor`, fill de la pàgina, que ocupa la dreta: la capçalera, la
   pantalla, la línia "So: ...", els controls i les disposicions del GEQ i del Combinator (amb els SOLO). Quan canviïs de
   lloc (`slot`), fes-ne un de nou amb el `Binding` del lloc nou.

```cpp
fxkit::ui::Binding b;
const std::string base = "fx/" + std::to_string (slot + 1);
b.state = [this, base] { return model().snapshot().ae (base); };       // el JSON de fx/N
b.set = [this, base] (const std::string& key, const wing::JValue& v)
{
    const std::string p = base + "/" + key;
    if (v.type == wing::JValue::Bool) model().putFlag (p, v.boolean());          // put*: crea la clau si no hi és
    else if (v.type == wing::JValue::Number) model().putNumber (p, v.number (0.0));
    else model().putText (p, v.str());
    owner.changed();
};
b.setModel = [this] (const std::string& code) { model().setFxModel (slot, code); owner.changed(); };
b.allowNone = true;                                                     // un lloc del rack pot ser NONE
b.unit = [this] { return owner.engine().unit (slot); };
b.where = [this] { return insertedAt (slot, true).joinIntoString (", ").toStdString(); };
// sense isOn / setOn: l'ON és de l'insert del canal, no de l'efecte
```

`putNumber`, `putText` i `putFlag` ja hi són a `WingModel`. `snapshot()` és const i `Snapshot::ae` en té la versió
const: torna un `const JValue*`, que és el que vol `state`.

L'editor mira l'estat 30 vegades per segon. Per tant, segueix els canvis que vinguin de M32-Edit, de WING Edit per OSC
o d'una memòria nova sense fer res més.

4. `tick()` ja no ha de llegir els mesuradors del lloc triat: ho fa l'editor amb `b.unit`. Només llegeix `rackOut` per
   al rack.
5. Fes les captures (`"Console Lab" --wing-shot carpeta`) i mira-les. La pàgina d'efectes ha de quedar com abans, amb
   els controls a la mateixa placa.

## 4b. Els llocs GATE i COMP: Wave Designer i Transient Designer (circuit)

`fxkit/dyn/` fa sonar dos models de dinàmica que el `NativeChain` no fa sonar (vegeu `fxkit/dyn/README.md`):
- **WAVE** (Wave Designer): el model de la WING, que el nucli té sense so (`wingdyn/WaveDesigner.h`, `make` nul). Està
  calibrat amb el Smack Attack.
- **SPLTD-C** (Transient Designer (circuit)): l'SPL Transient Designer de l'esquema del David, amb les claus del WAVE.

Al `WingEngine`, a cada lloc GATE / COMP (`NativeSlot`):
1. Una `fxkit::dyn::Unit` més per lloc.
2. Al fil de missatges (on es fa el `MixState`): `fxkit::dyn::cfgOf (json de ch/N/dyn)`. Si `kind != kNone`, el lloc
   sona amb la `Unit` (`configure`, sense memòria nova; `process (L, R, n)` en el lloc), no amb el `NativeChain`.
   Ara el WAVE dona `emulated = false`: s'ha de fer `true` quan `kindOf (mdl)` no és `kNone`.
3. El mesurador de reducció: `unit.grDb`.
4. El desplegable de models: `fxkit::dyn::circuits()` a la secció de circuits, al costat de `wing::circuitLibrary()`.
   `mixer::findDyn` (`core/mixer/MixerModel.h`) mostra com buscar-hi.

A la memòria (.snap), el SPLTD-C es desa com un WAVE (amb els seus valors) i la marca nostra fora d'`ae_data`, com el
LA-2A (circuit): `Model::setLabModel` / `labModel`.

Quan això estigui fet, posa al dia `core/wingdyn/README.md`: el WAVE ja sona (fxkit/dyn).

## 5. Proves i documentació

- Proves que han de passar: `m32_core_tests`, `wing_fx_verify` (8 "SENSE EFECTE"), `wing_fx_behaviour` (0),
  `fx_explore_test` i `fx_measure_selftest`.
- Copia a `tests/test_core.cpp` el bloc "fxkit: cada efecte com un plugin" de `tests/mixer_tests.cpp` del mesclador.
  Fa servir `fxkit::` i `Model::setFxModel` del mesclador: deixa'n la part de `fxkit` i adapta la de canviar de model a
  `wing::Model::setFxModel`.
- CLAUDE.md de M32Emu:
  - al mapa del codi: `fxkit/`, compartit amb el mesclador;
  - una regla: "Si canvies l'API de fxkit (`Unit`, `Binding`, `Info`), avisa el David: el mesclador la fa servir."
- README de M32Emu: la pàgina d'efectes és la de fxkit.

## 6. Canviar qui en té la font

Quan això estigui fet i les proves passin, **la font de fxkit passa a ser M32Emu**, com `core/`:

1. Al mesclador, `tools/nucli.txt` ja porta `core/NativeChain.h` i els fitxers de `fxkit/`. El David hi fa
   `tools/actualitza_nucli.sh`, compila i passa `mixer_tests` i `--plugin-selftest`.
2. Al CLAUDE.md del mesclador, la regla de `fxkit/` passa a dir: "és una còpia de M32Emu; no el modifiquis aquí".
3. Esborra aquest fitxer (`PER_A_M32EMU.md`) dels dos projectes.

## 7. Després (opcional): els efectes de la M32

Els 8 llocs del rack de la M32 (`m32::fxTypes()`, `plugin/FxView.cpp`) també podrien ser unitats de fxkit:
- una família "M32" al catàleg;
- un estat amb els paràmetres del tipus;
- `Unit` amb `m32::FxProcessor::processReal` directament;
- les pantalles de `FxView.cpp` a `FxGraphics.h`.

El mesclador els tindria als inserts sense fer res més (és a la seva llista de pendents).
