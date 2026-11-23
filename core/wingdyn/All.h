// wingdyn/All.h - La llista dels models de dinàmica (llocs GATE i COMP), en l'ordre de WING Edit / el manual (11.2).
// Codis i claus de la memòria real models_seccions_dinamiques.snap (tots els models, dos a cada canal).
#pragma once
#include "SourceExtractor.h"
#include "Circuits.h"
#include "WingComp.h"
#include "WingExp.h"
#include "WingGate.h"
#include "DynEq.h"
#include "DualDynEq.h"
#include "OneKnob.h"
#include "Lmt.h"
#include "Even88Comp.h"
#include "Bdx160.h"
#include "Bdx560.h"
#include "DrawMoreComp.h"
#include "Red3.h"
#include "Soul9000.h"
#include "SoulBus.h"
#include "EvenCompLim.h"
#include "EternalBliss.h"
#include "Fet76.h"
#include "LaLeveler.h"
#include "FairKid.h"
#include "NoStressor.h"
#include "Pia2250.h"
#include "Lta100.h"
#include "PseLa.h"
#include "WaveDesigner.h"
#include "AutoRider.h"
#include "SoulWarmth.h"
#include "Ducker.h"
#include "Soul9000Gate.h"
#include "Even88Gate.h"
#include "DrawMoreGate.h"
#include "Bdx902.h"

namespace wing {

inline const std::vector<DynModel>& dynLibrary()
{
    using namespace dyn;
    static const std::vector<DynModel> lib { wingComp(), wingExp(), wingGate(), dynEq(), dualDynEq(), oneKnob(), lmt(), even88Comp(), bdx160(), bdx560(), drawMore(), red3(), soul9000(), soulBus(), evenCompLim(), eternalBliss(), limiter76(), la(), fairKid(), noStressor(), pia2250(), lta100(), pseLa(), waveDesigner(), autoRider(), soulWarmth(), ducker(), soul9000Gate(), even88Gate(), drawMoreGate(), bdx902(), sourceExtractor() };
    return lib;
}

inline const DynModel* findDynModel (const std::string& code)
{
    // Al lloc de dinàmica d'un bus, el DRAW MORE Comp es diu "D241" (memòria real, bus 9); al canal, "D241C". Mateixes claus.
    if (code == "D241") return findDynModel ("D241C");
    for (const auto& m : dynLibrary()) if (code == m.code) return &m;
    return nullptr;
}

} // namespace wing
