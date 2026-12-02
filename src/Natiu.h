// Natiu.h - El que demana el sistema (Mac: Natiu.mm; a la resta, no fa res): portar una app al davant, engegar-ne una
// sense que passi al davant, les finestres d'aquesta app (on són, i una imatge de cadascuna) i fer-hi arribar el ratolí i
// el teclat (la finestra compartida d'un plugin: PluginView.h).
//
// Portar al davant (macOS 14 o més: l'activació "cooperativa"): una app no es pot posar al davant sola si una altra
// és l'activa. El control, que és l'activa, cedeix el lloc al motor (yieldTo) abans de demanar-li una finestra, i quan
// la té, l'activa (activateApp); el motor, en obrir-la, també s'activa (activateSelf). Sense això, la finestra s'obre
// darrere del control (JUCE només la posa al davant de les del motor).
//
// Les imatges: les finestres d'aquesta mateixa app es poden capturar sense el permís de gravar la pantalla
// (CGWindowListCreateImage: uns 2 ms per finestra).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>
#include <functional>
#include <vector>

namespace natiu
{
int processId();

// ---- Portar una app al davant -------------------------------------------------------------------------------------
void yieldTo (int pid);                     // (l'app activa) deixa que aquesta es posi al davant
void activateApp (int pid);                 // (l'app activa) posa aquesta al davant
void activateSelf();                        // aquesta app, al davant (si el sistema ho deixa)
int frontmostPid();                         // l'app que és al davant (les proves)
juce::String frontmostName();
// Engega una app (.app) amb arguments; activate: false, la que és al davant s'hi queda
bool launchApp (const juce::File& app, const juce::StringArray& args, bool activate);
// Clic a la icona del Dock (o obrir l'app des del Finder) quan ja és oberta
void onReopen (std::function<void()> f);

// ---- Les finestres d'aquesta app ------------------------------------------------------------------------------------
struct Win
{
    uint32_t id = 0;                        // el número de finestra del sistema
    juce::Rectangle<int> bounds;            // a la pantalla (punts; l'origen a dalt a l'esquerra, com JUCE)
    int layer = 0;                          // 0: les normals; més: menús, desplegables, ajudes...
};
std::vector<Win> ownWindows();              // les que es veuen, de la de més al davant a la de més al darrere
juce::Image grab (uint32_t id);             // la finestra sencera (amb la barra de títol), en píxels; nul·la si no hi és
uint32_t windowOf (juce::Component& c);     // la finestra d'un component (0: no és a la pantalla)

// ---- El ratolí i el teclat, com si fossin de debò --------------------------------------------------------------------
enum InputType { Down = 1, Drag, Up, Move, Wheel, Key, Exit };
struct Input
{
    int type = 0;
    float x = 0, y = 0;                     // punts, des de dalt a l'esquerra de la zona (top: on comença dins la finestra)
    int button = 0;                         // 0 esquerre, 1 dret, 2 el del mig
    int mods = 0;                           // ModShift | ModCtrl | ModAlt | ModCmd
    int clicks = 1;
    float dx = 0, dy = 0;                   // la roda (com MouseWheelDetails de JUCE) o el moviment (arrossegar)
    bool smooth = false;                    // la roda: precisa (trackpad)
    juce::String key;                       // tecla especial ("return", "left"...; Natiu.mm) o buit
    juce::String text;                      // el caràcter
};
enum { ModShift = 1, ModCtrl = 2, ModAlt = 4, ModCmd = 8 };
// A la finestra id; top: l'alçada de la barra de títol (punts) si (x, y) són del contingut
void inject (uint32_t id, float top, const Input& e);

#if ! JUCE_MAC
inline int processId() { return 0; }
inline void yieldTo (int) {}
inline void activateApp (int) {}
inline void activateSelf() {}
inline int frontmostPid() { return 0; }
inline juce::String frontmostName() { return {}; }
inline bool launchApp (const juce::File& app, const juce::StringArray& args, bool) { return app.startAsProcess (args.joinIntoString (" ")); }
inline void onReopen (std::function<void()>) {}
inline std::vector<Win> ownWindows() { return {}; }
inline juce::Image grab (uint32_t) { return {}; }
inline uint32_t windowOf (juce::Component&) { return 0; }
inline void inject (uint32_t, float, const Input&) {}
#endif
} // namespace natiu
