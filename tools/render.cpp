// Offline renderer: plays a note pattern through the engine and writes raw float32 stereo.
// Samples come in as raw float32 stereo files (any rate given with @rate), listed per layer.
//   render out.raw seconds bpm sr  L0=list.txt L1=... L2=... L3=...  key=value ...  @notes=t:note:vel;...
// A list file has one "path.raw@rate" per line.
#include "SfEngine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

using namespace sf;

static std::shared_ptr<Sample> loadRaw (const std::string& spec)
{
    auto at = spec.rfind ('@');
    const std::string path = spec.substr (0, at);
    const double rate = at == std::string::npos ? 44100.0 : std::atof (spec.c_str() + at + 1);
    FILE* f = std::fopen (path.c_str(), "rb");
    if (! f) return nullptr;
    std::vector<float> d;
    float buf[4096];
    size_t got;
    while ((got = std::fread (buf, sizeof (float), 4096, f)) > 0) d.insert (d.end(), buf, buf + got);
    std::fclose (f);
    auto s = std::make_shared<Sample>();
    s->sampleRate = rate;
    for (size_t i = 0; i + 1 < d.size(); i += 2) { s->l.push_back (d[i]); s->r.push_back (d[i + 1]); }
    s->name = path;
    if (! prepareSample (*s)) return nullptr;
    return s;
}

static void setParam (Params& p, const std::string& k, float v)
{
    auto b = [] (float x) { return x > 0.5f; };
    if (k.size() > 2 && k[0] == 'l' && k[1] >= '0' && k[1] <= '3' && k[2] == '.')
    {
        auto& L = p.layer[k[1] - '0'];
        const std::string f = k.substr (3);
        if (f == "on") L.on = b (v); else if (f == "level") L.levelDb = v; else if (f == "pitch") L.pitch = v;
        else if (f == "key") L.key = b (v); else if (f == "start") L.start = v; else if (f == "length") L.lengthSec = v;
        else if (f == "tone") L.tone = v; else if (f == "offset") L.offsetMs = v; else if (f == "reverse") L.reverse = b (v);
        else if (f == "pick") L.pick = (int) v; else std::fprintf (stderr, "unknown %s\n", k.c_str());
        return;
    }
    std::map<std::string, float*> fl = {
        { "metalMix", &p.metalMix }, { "metalTune", &p.metalTune }, { "metalDecay", &p.metalDecay }, { "metalBright", &p.metalBright },
        { "crushRate", &p.crushRate }, { "crushBits", &p.crushBits }, { "crushDrift", &p.crushDrift }, { "crushXover", &p.crushXover },
        { "crushDrive", &p.crushDrive }, { "crushMix", &p.crushMix }, { "attackMs", &p.attackMs }, { "frontMs", &p.frontMs },
        { "tailDb", &p.tailDb }, { "tailDecay", &p.tailDecay }, { "gateMs", &p.gateMs }, { "releaseMs", &p.releaseMs },
        { "rollScatter", &p.rollScatter }, { "rollPitch", &p.rollPitch }, { "rollCrush", &p.rollCrush }, { "rollFade", &p.rollFade },
        { "rollDrift", &p.rollDrift }, { "holdLoopMs", &p.holdLoopMs }, { "holdDuty", &p.holdDuty }, { "holdStep", &p.holdStep },
        { "holdScan", &p.holdScan }, { "widthLo", &p.widthLo }, { "widthHi", &p.widthHi }, { "spread", &p.spread },
        { "glueTail", &p.glueTail }, { "glueHits", &p.glueHits }, { "outDb", &p.outDb }, { "velSens", &p.velSens } };
    std::map<std::string, int*> in = { { "metalType", &p.metalType }, { "crushBand", &p.crushBand }, { "gateDiv", &p.gateDiv },
        { "rollCount", &p.rollCount }, { "rollDiv", &p.rollDiv }, { "holdChopDiv", &p.holdChopDiv } };
    std::map<std::string, bool*> bo = { { "metalKey", &p.metalKey }, { "crushOn", &p.crushOn }, { "crushSmooth", &p.crushSmooth },
        { "gateOn", &p.gateOn }, { "gateSync", &p.gateSync }, { "holdOn", &p.holdOn } };
    if (fl.count (k)) *fl[k] = v;
    else if (in.count (k)) *in[k] = (int) v;
    else if (bo.count (k)) *bo[k] = b (v);
    else std::fprintf (stderr, "unknown %s\n", k.c_str());
}

int main (int argc, char** argv)
{
    if (argc < 5) { std::fprintf (stderr, "usage: render out.raw seconds bpm sr [L0=list] [key=value] [@notes=t:note:vel[:len];...]\n"); return 1; }
    const std::string out = argv[1];
    const double seconds = std::atof (argv[2]);
    const float bpm = (float) std::atof (argv[3]);
    const double sr = std::atof (argv[4]);
    Params p;
    auto pools = std::make_shared<PoolSet>();
    pools->generation = 1;
    struct Ev { double t; int note; float vel; double len; };
    std::vector<Ev> evs;
    for (int a = 5; a < argc; ++a)
    {
        std::string s = argv[a];
        auto eq = s.find ('=');
        if (eq == std::string::npos) continue;
        const std::string k = s.substr (0, eq), v = s.substr (eq + 1);
        if (k.size() == 2 && k[0] == 'L')
        {
            std::ifstream lf (v);
            std::string line;
            while (std::getline (lf, line))
                if (! line.empty()) if (auto smp = loadRaw (line)) pools->layer[(size_t) (k[1] - '0')].push_back (smp);
        }
        else if (k == "@notes")
        {
            std::stringstream ss (v);
            std::string item;
            while (std::getline (ss, item, ';'))
            {
                Ev e { 0, 60, 1.0f, 0.2 };
                std::sscanf (item.c_str(), "%lf:%d:%f:%lf", &e.t, &e.note, &e.vel, &e.len);
                evs.push_back (e);
            }
        }
        else setParam (p, k, (float) std::atof (v.c_str()));
    }
    if (evs.empty()) evs.push_back ({ 0.05, 60, 1.0f, 0.2 });
    Engine eng;
    const int block = 256;
    eng.prepare (sr, block);
    eng.setPools (pools.get());
    std::vector<float> L (block), R (block);
    FILE* f = std::fopen (out.c_str(), "wb");
    const long total = (long) (seconds * sr);
    bool bad = false;
    for (long pos = 0; pos < total; pos += block)
    {
        const int n = (int) std::min ((long) block, total - pos);
        int done = 0;
        // split at events
        std::vector<std::pair<long, int>> cuts; // sample, +note / -note
        for (auto& e : evs)
        {
            const long on = (long) (e.t * sr), off = (long) ((e.t + e.len) * sr);
            if (on >= pos && on < pos + n) cuts.push_back ({ on, e.note + 1000 * (int) (e.vel * 100) });
            if (off >= pos && off < pos + n) cuts.push_back ({ off, -e.note - 1 });
        }
        std::sort (cuts.begin(), cuts.end());
        for (auto& c : cuts)
        {
            const int at = (int) (c.first - pos);
            if (at > done) { eng.process (L.data() + done, R.data() + done, at - done, p, bpm); done = at; }
            if (c.second >= 0) eng.noteOn (c.second % 1000, (float) (c.second / 1000) / 100.0f, p, bpm);
            else eng.noteOff (-c.second - 1);
        }
        if (n > done) eng.process (L.data() + done, R.data() + done, n - done, p, bpm);
        for (int i = 0; i < n; ++i)
        {
            if (! std::isfinite (L[(size_t) i]) || ! std::isfinite (R[(size_t) i])) bad = true;
            float fr[2] = { L[(size_t) i], R[(size_t) i] };
            std::fwrite (fr, sizeof (float), 2, f);
        }
    }
    std::fclose (f);
    std::printf ("tail %.2f s, voices at end %d%s\n", eng.tailSeconds (p, bpm), eng.activeVoices(), bad ? ", NON-FINITE OUTPUT" : "");
    return bad ? 2 : 0;
}
