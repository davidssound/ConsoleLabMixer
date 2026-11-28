// MultiCard.h - Diverses targetes de so a la vegada (Mac): un dispositiu agregat de CoreAudio, privat (només el veu
// l'app), fet amb les targetes que es triïn. Una fa de rellotge; les altres hi corregeixen la deriva (drift). Les
// entrades i les sortides van seguides, en l'ordre de la llista: la primera targeta, IN 1..n; la segona, a continuació.
// JUCE l'obre com una targeta més (pel nom, kName). Sense JUCE. Fora del Mac, no hi ha targetes (list() buida).
#pragma once
#include <string>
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

} // namespace multicard
