// wingfx/All.h - La llista de tots els efectes de la WING, en l'ordre de la pàgina d'efectes.
//
// Cada model és en un fitxer propi, per famílies:
//   reverb/   HALL ROOM CHAMBER PLATE CONCERT AMBI VSS3 V-ROOM V-REV V-PLATE BPLATE GATED REVERSE DEL/REV SHIMMER SPRING
//   delay/    ST-DL TAP-DL TAPE-DL OILCAN BBD-DL
//   mod/      DIMCRS CHORUS FLANGER ROTARY PHASER PANNER MOOD V-IMG
//   pitch/    PITCH DOUBLE PCORR
//   exciter/  EXCITER ENHANCE TAPE
//   sub/      P-BASS SUB SUB-M
//   amp/      RACKAMP UKROCK ANGEL JAZZC DELUXE BODY
//   eq/       GEQ PIA PULSAR SOUL E88 E84 F110 MACH4 DEQ3
//   dyn/      C5-CMB LIMITER DE-S2
//   strip/    *EVEN* *SOUL* *VINTAGE* *BUS* *MASTER*
//   other/    SPKMAN EXT
// Per afegir-ne un: fes-ne el fitxer (copia'n un de semblant), inclou-lo aquí i posa'l a la llista.
#pragma once
#include "reverb/Hall.h"
#include "reverb/Room.h"
#include "reverb/Chamber.h"
#include "reverb/Plate.h"
#include "reverb/Concert.h"
#include "reverb/Ambi.h"
#include "reverb/Vss3.h"
#include "reverb/VRoom.h"
#include "reverb/VRev.h"
#include "reverb/VPlate.h"
#include "reverb/BPlate.h"
#include "reverb/Gated.h"
#include "reverb/Reverse.h"
#include "reverb/DelRev.h"
#include "reverb/Shimmer.h"
#include "reverb/Spring.h"
#include "delay/StDl.h"
#include "delay/TapDl.h"
#include "delay/TapeDl.h"
#include "delay/Oilcan.h"
#include "delay/BbdDl.h"
#include "mod/DimCrs.h"
#include "mod/Chorus.h"
#include "mod/Flanger.h"
#include "mod/Rotary.h"
#include "mod/Phaser.h"
#include "mod/Panner.h"
#include "mod/Mood.h"
#include "mod/VImg.h"
#include "pitch/Pitch.h"
#include "pitch/Double.h"
#include "pitch/PCorr.h"
#include "exciter/Exciter.h"
#include "exciter/Enhance.h"
#include "exciter/Tape.h"
#include "sub/PBass.h"
#include "sub/Sub.h"
#include "sub/SubM.h"
#include "amp/RackAmp.h"
#include "amp/UkRock.h"
#include "amp/Angel.h"
#include "amp/JazzC.h"
#include "amp/Deluxe.h"
#include "amp/Body.h"
#include "eq/Geq.h"
#include "eq/Pia.h"
#include "eq/Pulsar.h"
#include "eq/Soul.h"
#include "eq/E88.h"
#include "eq/E84.h"
#include "eq/F110.h"
#include "eq/Mach4.h"
#include "eq/Deq3.h"
#include "dyn/C5Cmb.h"
#include "dyn/Limiter.h"
#include "dyn/DeS2.h"
#include "strip/Even.h"
#include "strip/SoulCh.h"
#include "strip/Vintage.h"
#include "strip/Bus.h"
#include "strip/Master.h"
#include "other/SpkMan.h"
#include "other/Ext.h"

namespace wing {

inline const std::vector<FxModel>& fxLibrary()
{
    using namespace fx;
    static const std::vector<FxModel> lib {
        // Reverbs (11.4)
        hall(), room(), chamber(), plate(), concert(), ambi(), vss3(), vroom(), vrev(), vplate(), bplate(), gated(), reverse(), delrev(), shimmer(), spring(),
        // Delays (11.5)
        stdl(), tapdl(), tapedl(), oilcan(), bbddl(),
        // Modulació (11.6)
        dimcrs(), chorus(), flanger(), rotary(), phaser(), panner(), mood(), vimg(),
        // Pitch (11.7)
        pitch(), doubleVocal(), pcorr(),
        // Excitadors (11.8)
        exciter(), enhance(), tape(),
        // Subharmònics (11.9)
        pbass(), subOctaver(), subMonster(),
        // Amplificadors (11.10)
        rackamp(), ukrock(), angel(), jazzc(), deluxe(), body(),
        // EQ, dinàmica i channel strips
        geq(), pia(), pulsar(), soul(), e88(), e84(), f110(), mach4(), deq3(),
        c5cmb(), limiter(), des2(),
        even(), soulChannel(), vintage(), busChannel(), mastering(),
        // Altres
        spkman(), ext() };
    return lib;
}

} // namespace wing
