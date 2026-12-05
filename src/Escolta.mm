// Escolta.mm - El classificador de sons d'Apple (SoundAnalysis, macOS 12 o més) per a cada canal: vegeu Escolta.h.
// Una cua sèrie fa tota la feina: l'espectre (Recon.h, Listener::audio) i l'analitzador de cada canal
// (SNAudioStreamAnalyzer, amb la classificació de sèrie: 303 sons). El que diu arriba a l'observador, a la mateixa cua.
#import <AVFoundation/AVFoundation.h>
#import <SoundAnalysis/SoundAnalysis.h>
#include "Escolta.h"
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace
{
struct Chan
{
    mixer::recon::Listener lis;
    double fs = 0.0;
    int64_t pos = 0;
    SNAudioStreamAnalyzer* an = nil;
    id obs = nil;
    AVAudioFormat* fmt = nil;
    std::vector<float> raw;                            // (keep) els últims Escolta::kKeepSecs, en anell
    size_t rawAt = 0;
    bool rawFull = false;
};
}

struct Escolta::Impl
{
    dispatch_queue_t queue = dispatch_queue_create ("Console Lab Mixer: escolta", DISPATCH_QUEUE_SERIAL);
    mutable std::mutex lock;                           // (els Listener i el resultat: la cua hi escriu, results() el llegeix)
    std::map<int, std::unique_ptr<Chan>> chans;        // (la cua)
    std::set<int> keeping;                             // (la cua) els canals que en guarden el so (keep)
    std::map<int, std::string> fixed;                  // (la cua) els instruments triats a mà (fix)
    std::map<int, std::string> named;                  // (la cua) i els que diu el nom de cada canal (setNames)
    std::string style;                                 // (la cua) l'estil de l'EQ (setStyle)
    std::vector<Escolta::Result> latest;               // l'últim resultat (update)
    std::atomic<bool> pending { false };
    void compute();                                    // (la cua)
};

// L'observador d'un canal: cada finestra, les etiquetes que ens diuen alguna cosa (Recon.h, labelMap)
@interface CLMEscoltaObs : NSObject <SNResultsObserving>
{
@public
    Escolta::Impl* impl;
    Chan* chan;
}
@end

@implementation CLMEscoltaObs
- (void) request: (id<SNRequest>) request didProduceResult: (id<SNResult>) result
{
    (void) request;
    if (! [result isKindOfClass: [SNClassificationResult class]]) return;
    SNClassificationResult* r = (SNClassificationResult*) result;
    std::vector<std::pair<std::string, float>> labels;
    for (SNClassification* c in r.classifications)
    {
        if (c.confidence < 0.05) continue;
        const char* u = c.identifier.UTF8String;
        if (u == nullptr) continue;
        const std::string l = u;
        for (const auto& m : mixer::recon::labelMap())
            if (l == m.label) { labels.push_back ({ l, (float) c.confidence }); break; }
    }
    const double t0 = CMTimeGetSeconds (r.timeRange.start), t1 = t0 + CMTimeGetSeconds (r.timeRange.duration);
    const std::lock_guard<std::mutex> g (impl->lock);
    chan->lis.window (t0, t1, std::move (labels));
}
- (void) request: (id<SNRequest>) request didFailWithError: (NSError*) error { (void) request; (void) error; }
- (void) requestDidComplete: (id<SNRequest>) request { (void) request; }
@end

Escolta::Escolta() : impl (std::make_unique<Impl>()) {}
Escolta::~Escolta()
{
    dispatch_sync (impl->queue, ^{});                  // (el que quedava a la cua, abans d'esborrar-ho)
}

bool Escolta::available()
{
    if (@available (macOS 12.0, *)) return NSClassFromString (@"SNClassifySoundRequest") != nil;
    return false;
}

// (la cua) l'analitzador d'un canal, per a aquesta freqüència
API_AVAILABLE (macos (12.0))
static bool makeAnalyzer (Escolta::Impl* impl, Chan& c, double fs)
{
    c.fs = fs; c.pos = 0;
    c.fmt = [[AVAudioFormat alloc] initWithCommonFormat: AVAudioPCMFormatFloat32 sampleRate: fs channels: 1 interleaved: NO];
    c.an = [[SNAudioStreamAnalyzer alloc] initWithFormat: c.fmt];
    NSError* err = nil;
    SNClassifySoundRequest* req = [[SNClassifySoundRequest alloc] initWithClassifierIdentifier: SNClassifierIdentifierVersion1 error: &err];
    if (req == nil) { c.an = nil; return false; }
    req.windowDuration = CMTimeMakeWithSeconds (1.5, 48000);
    req.overlapFactor = 0.5;
    CLMEscoltaObs* o = [[CLMEscoltaObs alloc] init];
    o->impl = impl; o->chan = &c;
    c.obs = o;
    if (! [c.an addRequest: req withObserver: o error: &err]) { c.an = nil; return false; }
    return true;
}

void Escolta::feed (int id, const float* x, int n, double fs)
{
    if (n <= 0 || ! available()) return;
    if (@available (macOS 12.0, *))
    {
        AVAudioFormat* fmt = [[AVAudioFormat alloc] initWithCommonFormat: AVAudioPCMFormatFloat32 sampleRate: fs channels: 1 interleaved: NO];
        AVAudioPCMBuffer* buf = [[AVAudioPCMBuffer alloc] initWithPCMFormat: fmt frameCapacity: (AVAudioFrameCount) n];
        buf.frameLength = (AVAudioFrameCount) n;
        std::copy (x, x + n, buf.floatChannelData[0]);
        Impl* im = impl.get();
        dispatch_async (impl->queue, ^{
            Chan* c = nullptr;
            {
                const std::lock_guard<std::mutex> g (im->lock);
                auto& p = im->chans[id];
                if (p == nullptr) p = std::make_unique<Chan>();
                c = p.get();
            }
            if (c->an == nil || std::abs (c->fs - fs) > 0.5)
            {
                if (c->an != nil) [c->an completeAnalysis];
                if (! makeAnalyzer (im, *c, fs)) return;
            }
            {
                const std::lock_guard<std::mutex> g (im->lock);
                c->lis.audio (buf.floatChannelData[0], n, fs);
            }
            if (im->keeping.count (id) != 0)                                  // (keep: a l'anell)
            {
                if (c->raw.empty()) c->raw.assign ((size_t) (kKeepSecs * fs), 0.0f);
                const float* x0 = buf.floatChannelData[0];
                for (int i = 0; i < n; ++i)
                {
                    c->raw[c->rawAt] = x0[i];
                    if (++c->rawAt == c->raw.size()) { c->rawAt = 0; c->rawFull = true; }
                }
            }
            [c->an analyzeAudioBuffer: buf atAudioFramePosition: c->pos];      // (les finestres plenes: a l'observador)
            c->pos += n;
        });
    }
}

void Escolta::reset()
{
    Impl* im = impl.get();
    dispatch_sync (impl->queue, ^{
        std::map<int, std::unique_ptr<Chan>> old;
        {
            const std::lock_guard<std::mutex> g (im->lock);
            old.swap (im->chans);
            im->latest.clear();
        }
        for (auto& [id, c] : old) if (c->an != nil) [c->an removeAllRequests];
    });
}

void Escolta::reset (int id)
{
    Impl* im = impl.get();
    dispatch_async (impl->queue, ^{
        std::unique_ptr<Chan> old;
        {
            const std::lock_guard<std::mutex> g (im->lock);
            auto it = im->chans.find (id);
            if (it == im->chans.end()) return;
            old = std::move (it->second);
            im->chans.erase (it);
        }
        if (old->an != nil) [old->an removeAllRequests];
    });
}

void Escolta::fix (int id, const std::string& key)
{
    Impl* im = impl.get();
    const std::string k = key;
    dispatch_async (impl->queue, ^{ if (k.empty()) im->fixed.erase (id); else im->fixed[id] = k; });
}

void Escolta::setStyle (const std::string& profile)
{
    Impl* im = impl.get();
    const std::string p = profile;
    dispatch_async (impl->queue, ^{ im->style = p; });
}

void Escolta::forgetFixed()
{
    Impl* im = impl.get();
    dispatch_async (impl->queue, ^{ im->fixed.clear(); });
}

void Escolta::setNames (const std::map<int, std::string>& keys)
{
    Impl* im = impl.get();
    const std::map<int, std::string> k = keys;
    dispatch_async (impl->queue, ^{ im->named = k; });
}

void Escolta::keep (int id, bool on)
{
    Impl* im = impl.get();
    dispatch_async (impl->queue, ^{
        if (on) { im->keeping.insert (id); return; }
        im->keeping.erase (id);
        const std::lock_guard<std::mutex> g (im->lock);
        if (auto it = im->chans.find (id); it != im->chans.end()) { it->second->raw = {}; it->second->rawAt = 0; it->second->rawFull = false; }
    });
}

void Escolta::finish()
{
    Impl* im = impl.get();
    dispatch_sync (impl->queue, ^{
        for (auto& [id, c] : im->chans) if (c->an != nil) { [c->an completeAnalysis]; c->an = nil; }
        im->compute();
    });
}

// (la cua) El resultat: què és cada canal (tots junts: la bateria), l'EQ i el COMP de partida
void Escolta::Impl::compute()
{
    std::vector<Result> v;
    std::vector<mixer::recon::Evidence> ev;
    std::vector<const mixer::recon::Listener*> lis;
    {
        // (les finestres del classificador poden arribar d'un altre fil: el lock; els blocs del so només els escriu aquesta
        // cua, i la simulació del compressor, que és el que costa, els llegeix sense)
        const std::lock_guard<std::mutex> g (lock);
        for (const auto& [id, c] : chans) { Result r; r.id = id; v.push_back (r); ev.push_back (c->lis.evidence()); lis.push_back (&c->lis); }
    }
    // (els triats a mà que encara no han sonat: també hi són)
    const size_t heardN = v.size();
    for (const auto& [id, key] : fixed) if (chans.count (id) == 0) { Result r; r.id = id; v.push_back (r); ev.emplace_back(); }
    // el que se sent (amb els triats a mà) i l'instrument (amb els triats i, als altres, el que diu el nom del canal; "?":
    // com se sent)
    std::vector<std::string> fix, all;
    std::vector<bool> byName;
    for (const auto& r : v)
    {
        auto it = fixed.find (r.id);
        const std::string f = it != fixed.end() ? it->second : std::string();
        auto nt = named.find (r.id);
        const bool nm = f.empty() && nt != named.end() && mixer::recon::source (nt->second) != nullptr;
        fix.push_back (f);
        all.push_back (nm ? nt->second : f);
        byName.push_back (nm);
    }
    const auto heardAs = mixer::recon::assign (ev, fix);
    const auto guesses = std::find (byName.begin(), byName.end(), true) != byName.end() ? mixer::recon::assign (ev, all) : heardAs;
    for (size_t k = 0; k < v.size(); ++k)
    {
        Result& r = v[k];
        r.guess = guesses[k];
        if (byName[k]) r.guess.why = "nom";
        r.sense = heardAs[k];
        r.lc = (float) mixer::recon::lcFor (r.guess.key, style);
        if (k >= heardN) continue;
        r.secs = ev[k].secs; r.peakDb = ev[k].peakDb; r.bands = ev[k].bands;
        for (const auto& [l, x] : ev[k].conf) r.top.push_back ({ l, x });
        std::sort (r.top.begin(), r.top.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
        if (r.top.size() > 5) r.top.resize (5);
        if (r.secs > 0.0f)                                  // (sona: si no se sap què és, les receptes genèriques i sense LO CUT)
        {
            const float lc = r.lc;
            r.eq = mixer::recon::eqFor (r.guess.key, ev[k].spec, lc, style);
            r.comp = mixer::recon::compFor (r.guess.key, *lis[k], mixer::recon::filterChange (ev[k].spec, lc, r.eq));
            r.gate = mixer::recon::gateFor (r.guess.key, *lis[k]);
            r.kw = (float) mixer::recon::filterChange (ev[k].spec, lc, r.eq, 48000.0, true);
        }
    }
    const std::lock_guard<std::mutex> g (lock);
    latest = std::move (v);
}

void Escolta::update (bool wait)
{
    Impl* im = impl.get();
    if (wait) { dispatch_sync (impl->queue, ^{ im->compute(); }); return; }
    if (impl->pending.exchange (true)) return;                         // (ja n'hi ha un a la cua)
    dispatch_async (impl->queue, ^{ im->pending = false; im->compute(); });
}

Escolta::Plan Escolta::plan (int id, const std::string& key, float lcHz, const std::vector<mixer::pq::Band>& eqNow, bool ownEq)
{
    __block Plan p;
    Impl* im = impl.get();
    const std::string k = key;
    const std::vector<mixer::pq::Band> now = eqNow;
    dispatch_sync (impl->queue, ^{
        auto it = im->chans.find (id);
        if (it == im->chans.end()) return;
        const Chan& c = *it->second;
        const auto& lis = c.lis;
        p.secs = lis.heardSecs();
        p.peak = (float) lis.peakLevel();
        if (p.secs <= 0.0f) return;
        p.ok = true;
        const auto spec = lis.spectrum();
        p.eq = mixer::recon::eqFor (k, spec, lcHz > 0.0f ? lcHz : (float) mixer::recon::lcFor (k, im->style), im->style);
        const auto& eq = ownEq ? p.eq : now;
        if (const size_t n = c.rawFull ? c.raw.size() : c.rawAt; n > 0)
        {
            // el so que se n'ha guardat, pel LO CUT (12 dB/oct) i l'EQ de debò: el que sentirà el compressor
            std::vector<mixer::pq::Band> f = eq;
            if (lcHz > 0.0f) { mixer::pq::Band lc; lc.shape = mixer::pq::LowCut; lc.f = lcHz; lc.q = 1.0; lc.slope = 12; f.insert (f.begin(), lc); }
            auto filt = std::make_unique<mixer::pq::Eq>();
            filt->configure (f.data(), (int) f.size(), c.fs);
            auto post = std::make_unique<mixer::recon::Listener>();
            std::vector<float> x (4096);
            for (size_t done = 0, at = c.rawFull ? c.rawAt : 0; done < n;)
            {
                const size_t m = std::min ({ x.size(), n - done, c.raw.size() - at });
                std::copy (c.raw.begin() + (std::ptrdiff_t) at, c.raw.begin() + (std::ptrdiff_t) (at + m), x.begin());
                filt->process (x.data(), nullptr, (int) m);
                post->audio (x.data(), (int) m, c.fs);
                done += m; at = (at + m) % c.raw.size();
            }
            p.comp = mixer::recon::compFor (k, *post, 0.0, &lis);
        }
        else p.comp = mixer::recon::compFor (k, lis, mixer::recon::filterChange (spec, lcHz, eq));
        p.gate = mixer::recon::gateFor (k, lis);
    });
    return p;
}

std::vector<Escolta::Result> Escolta::results() const
{
    const std::lock_guard<std::mutex> g (impl->lock);
    return impl->latest;
}
