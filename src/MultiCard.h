// MultiCard.h - Diverses targetes de so a la vegada (Mac): un dispositiu agregat de CoreAudio, privat (només el veu
// l'app), fet amb les targetes que es triïn. Una fa de rellotge; les altres hi corregeixen la deriva (drift). Les
// entrades i les sortides van seguides, en l'ordre de la llista: la primera targeta, IN 1..n; la segona, a continuació
// (l'app renumera les entrades i les sortides, cadascuna en el seu ordre: channelMap).
// JUCE l'obre com una targeta més (pel nom, kName). Sense JUCE. Fora del Mac, no hi ha targetes (list() buida).
#pragma once
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace multicard {

inline constexpr const char* kName = "Console Lab Mixer (diverses targetes)";
inline constexpr const char* kUid = "com.davidssound.consolelabmixer.agregat";
inline constexpr const char* kTestName = "Console Lab Mixer (prova)";      // (les proves: no topen amb el de l'app oberta)
inline constexpr const char* kTestUid = "com.davidssound.consolelabmixer.agregat.prova";

struct Device { std::string uid, name; int ins = 0, outs = 0; double rate = 0; };

// Les targetes del sistema (sense els agregats: ni el nostre ni els d'Audio MIDI Setup)
std::vector<Device> list();
// Fa (o refà) l'agregat amb aquestes targetes (UID, en aquest ordre; com a mínim dues); clock: la del rellotge (si no
// hi és, la primera). Torna false i el motiu si no surt.
// uid: el de l'agregat (les proves en fan servir un altre, kTestUid, per no topar amb el de l'app oberta).
bool create (const std::vector<std::string>& uids, const std::string& clock, std::string& err, const char* uid = kUid);
// El treu (si hi és)
void destroy (const char* uid = kUid);
// Ara hi és?
bool exists();
// L'ordre de les targetes a l'agregat d'ara (UID), el dels canals: les entrades i les sortides de la primera van primer
std::vector<std::string> order (const char* uid = kUid);
// Totes les targetes de l'agregat a la mateixa freqüència: l'agregat només canvia la del rellotge, i les altres es
// quedarien a la seva (amb la deriva corregida, és a dir, convertida). Posa la freqüència a les que no la tenen; les que
// no la poden fer van a 'failed' (el nom). Torna quantes ha canviat.
int syncRates (double rate, std::vector<std::string>& failed, const char* uid = kUid);
// Una targeta (UID) a una freqüència, si la pot fer (també per tornar-la on era)
bool setRate (const std::string& deviceUid, double rate);

// Les entrades i les sortides, cadascuna en el seu ordre. L'agregat les posa totes en l'ordre de les targetes (el
// mateix per a entrades i sortides, i hi són totes); l'app les renumera: map[k] és el número (des de 0) que fa servir el
// mesclador per al canal k de l'agregat, o -1 si la targeta no s'ha triat en aquella columna (no s'hi fa servir).
//   agg: les targetes de l'agregat, en ordre, amb quants canals (d'entrada o de sortida) té cada una; order: les
//   triades, en l'ordre que es vol (UID; les que no són a l'agregat no compten).
inline std::vector<int> channelMap (const std::vector<std::pair<std::string, int>>& agg, const std::vector<std::string>& order)
{
    std::vector<std::string> want;
    for (const auto& u : order)
        if (std::find (want.begin(), want.end(), u) == want.end()
            && std::any_of (agg.begin(), agg.end(), [&] (const auto& c) { return c.first == u; })) want.push_back (u);
    auto countOf = [&] (const std::string& u) { for (const auto& c : agg) if (c.first == u) return std::max (0, c.second); return 0; };
    std::vector<int> map;
    for (const auto& c : agg)
    {
        const bool used = std::find (want.begin(), want.end(), c.first) != want.end();
        int start = 0;                                   // on comença aquesta targeta en l'ordre que es vol
        for (const auto& u : want) { if (u == c.first) break; start += countOf (u); }
        for (int i = 0; i < std::max (0, c.second); ++i) map.push_back (used ? start + i : -1);
    }
    return map;
}
// L'ordre de l'agregat per a unes entrades i unes sortides: les de les entrades i, després, les que només són de sortida
inline std::vector<std::string> aggregateOrder (const std::vector<std::string>& ins, const std::vector<std::string>& outs)
{
    std::vector<std::string> v;
    for (const auto* l : { &ins, &outs })
        for (const auto& u : *l) if (std::find (v.begin(), v.end(), u) == v.end()) v.push_back (u);
    return v;
}

} // namespace multicard
