// Squeaky Clean - an MPC insert effect by ECHOSCAPE
//
// An 8-band look-ahead gate for cleaning loops and recordings: cymbal ring under a drum
// loop, low rumble trails, buzz on a fading guitar note, room noise between hits.
//
// Signal flow:
//   input -> 5 ms look-ahead delay -> split into 8 bands (perfect reconstruction)
//         -> each band gated by its own detector (run on the undelayed input, so gates
//            open just BEFORE a hit arrives and transients stay intact)
//         -> sum -> [Invert: output only what was removed] [Keep: blend removed back in]
//   Modes: Manual (your threshold), Noise Gate / Transients / Bleach (thresholds set
//   automatically from each band's measured noise floor; Bleach = hard, full-depth gating).
//   Band trims raise/lower each band's threshold; Solo listens to single bands.
// Latency: 5 ms (221 samples), reported to the MPC.

#include "mpc_plugin.h"
#include "SqueakyEngine.h"

namespace {

enum P
{
    kOutput = 0, kMode, kThreshold, kRange, kRelease, kHold, kInvert, kKeep,
    kTrim1, kSolo1 = kTrim1 + sq::kBands, kNumParams = kSolo1 + sq::kBands
};

const char* kBandNames[sq::kBands] = { "Sub", "Bass", "Low Mid", "Mid", "Hi Mid", "Presence", "Bright", "Air" };
const char* kSoloNames[sq::kBands] = { "Solo Sub", "Solo Bass", "Solo LoMid", "Solo Mid", "Solo HiMid", "Solo Pres", "Solo Brt", "Solo Air" };
constexpr int kLatency = 221; // round(5 ms * 44100), the MPC's fixed rate

} // namespace

class SqueakyClean : public mpc::Plugin
{
public:
    SqueakyClean() : mpc::Plugin (makeInfo())
    {
        addParam (mpc::floatParam ("output", "Output", -24.0f, 12.0f, 0.0f, "dB", 1));
        addParam (mpc::choiceParam ("mode", "Mode", { "Manual", "Noise Gate", "Transients", "Bleach" }, 1));
        addParam (mpc::floatParam ("threshold", "Threshold", -80.0f, 0.0f, -40.0f, "dB", 1));
        addParam (mpc::floatParam ("range", "Range", -90.0f, 0.0f, -40.0f, "dB", 1));
        addParam (mpc::logParam ("release", "Release", 5.0f, 500.0f, 80.0f, "ms", 0));
        addParam (mpc::floatParam ("hold", "Hold", 0.0f, 200.0f, 20.0f, "ms", 0));
        addParam (mpc::boolParam ("invert", "Invert", false));
        addParam (mpc::floatParam ("keep", "Keep", 0.0f, 100.0f, 0.0f, "%", 0));
        for (int b = 0; b < sq::kBands; ++b)
            addParam (mpc::floatParam (("trim_" + std::to_string (b + 1)).c_str(), kBandNames[b], -24.0f, 24.0f, 0.0f, "dB", 1));
        for (int b = 0; b < sq::kBands; ++b)
            addParam (mpc::boolParam (("solo_" + std::to_string (b + 1)).c_str(), kSoloNames[b], false));

        //                      out mode thr range rel hold inv keep | trims x8               | solos x8
        program ("Clean Drums",   { 0, 1, -40, -40,  80, 20, 0,  0,   0, 0, 0, 0, 0, 0, 0, 0 });
        program ("Transients",    { 0, 2, -40, -50,  15, 10, 0,  0,   0, 0, 0, 0, 0, 0, 0, 0 });
        program ("Bleach",        { 0, 3, -40, -90,  30, 15, 0,  0,   0, 0, 0, 0, 0, 0, 0, 0 });
        program ("Cymbal Ring",   { 0, 1, -40, -60,  60, 15, 0,  0,  -6,-6, 0, 0, 0, 3, 6, 6 });
        program ("Guitar Buzz",   { 0, 1, -40, -35, 200, 60, 0, 10,   0, 0, 0, 0, 3, 6, 6, 3 });
        program ("Rumble Trail",  { 0, 1, -40, -60, 120, 30, 0,  0,   9, 6, 0, 0, 0, 0, 0, 0 });
        program ("Removed Only",  { 0, 1, -40, -60,  80, 20, 1,  0,   0, 0, 0, 0, 0, 0, 0, 0 });
    }

    void prepare (double sampleRate, int) override
    {
        engine.prepare (sampleRate);
        outGain = echo_db (get (kOutput));
    }

    void reset() override { engine.reset(); }

    void process (mpc::ProcessContext& ctx) override
    {
        if (ctx.numInputs < 2 || ctx.numOutputs < 2) return;
        const int n = ctx.numFrames;

        sq::Settings s;
        s.mode = getInt (kMode);
        s.thresholdDb = get (kThreshold);
        s.rangeDb = get (kRange);
        s.releaseMs = get (kRelease);
        s.holdMs = get (kHold);
        s.invert = getBool (kInvert);
        s.keep = get (kKeep) * 0.01f;
        for (int b = 0; b < sq::kBands; ++b)
        {
            s.bandOffsetDb[(size_t) b] = get (kTrim1 + b);
            s.solo[(size_t) b] = getBool (kSolo1 + b);
        }

        engine.process (ctx.inputs[0], ctx.inputs[1], ctx.outputs[0], ctx.outputs[1], n, s);

        const float target = echo_db (get (kOutput));
        const float step = (target - outGain) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            outGain += step;
            ctx.outputs[0][i] *= outGain;
            ctx.outputs[1][i] *= outGain;
        }
        outGain = target;
    }

private:
    static float echo_db (float db) { return std::pow (10.0f, db / 20.0f); }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Squeaky Clean";
        info.vendor = "ECHOSCAPE";
        info.uniqueId = MPC_FOURCC ('E', 'Z', '4', 'S');
        info.version = 1200;
        info.isInstrument = false;
        info.numInputs = 2;
        info.numOutputs = 2;
        info.latencySamples = kLatency;
        info.tailSamples = kLatency;
        return info;
    }

    void program (const char* name, std::vector<float> v)
    {
        v.resize ((size_t) kNumParams, 0.0f);
        addProgram (name, std::move (v));
    }

    sq::Engine engine;
    float outGain = 1.0f;
};

MPC_PLUGIN_ENTRY (SqueakyClean)
