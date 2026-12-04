// Escolta.mm - El classificador de sons d'Apple (SoundAnalysis, macOS 12 o més) per a cada canal: vegeu Escolta.h.
// Una cua sèrie fa tota la feina: l'espectre (Recon.h, Listener::audio) i l'analitzador de cada canal
// (SNAudioStreamAnalyzer, amb la classificació de sèrie: 303 sons). El que diu arriba a l'observador, a la mateixa cua.
#import <AVFoundation/AVFoundation.h>
#import <SoundAnalysis/SoundAnalysis.h>
#include "Escolta.h"
#include <cmath>
#include <map>
#include <mutex>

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
};
}

struct Escolta::Impl
{
    dispatch_queue_t queue = dispatch_queue_create ("Console Lab Mixer: escolta", DISPATCH_QUEUE_SERIAL);
    mutable std::mutex lock;                           // (els Listener: la cua hi escriu, results() els llegeix)
    std::map<int, std::unique_ptr<Chan>> chans;        // (la cua; el mapa no canvia mentre results() el llegeix: lock)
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
        }
        for (auto& [id, c] : old) if (c->an != nil) [c->an removeAllRequests];
    });
}

void Escolta::finish()
{
    Impl* im = impl.get();
    dispatch_sync (impl->queue, ^{
        for (auto& [id, c] : im->chans) if (c->an != nil) { [c->an completeAnalysis]; c->an = nil; }
    });
}

std::vector<Escolta::Result> Escolta::results() const
{
    std::vector<Result> v;
    std::vector<mixer::recon::Evidence> ev;
    {
        const std::lock_guard<std::mutex> g (impl->lock);
        for (const auto& [id, c] : impl->chans) { Result r; r.id = id; v.push_back (r); ev.push_back (c->lis.evidence()); }
    }
    const auto guesses = mixer::recon::assign (ev);
    for (size_t k = 0; k < v.size(); ++k)
    {
        Result& r = v[k];
        r.guess = guesses[k]; r.secs = ev[k].secs; r.peakDb = ev[k].peakDb; r.bands = ev[k].bands;
        for (const auto& [l, x] : ev[k].conf) r.top.push_back ({ l, x });
        std::sort (r.top.begin(), r.top.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
        if (r.top.size() > 5) r.top.resize (5);
        if (const auto* src = mixer::recon::source (r.guess.key)) r.eq = mixer::recon::eqFor (r.guess.key, ev[k].spec, (float) src->lc);
    }
    return v;
}
