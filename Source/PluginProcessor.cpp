#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&] (const char* id, const char* name, float def)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name,
                                                      NormalisableRange<float> (0.f, 1.f, 0.001f), def));
    };
    knob ("tune",   "Tune",   0.8f);
    knob ("grit",   "Grit",   0.15f);
    knob ("warmth", "Warmth", 0.3f);
    knob ("air",    "Air",    0.4f);
    knob ("wobble", "Wobble", 0.3f);
    knob ("jet",    "Jet",    0.1f);
    knob ("echo",   "Echo",   0.25f);
    knob ("space",  "Space",  0.25f);
    knob ("mix",    "Mix",    1.0f);
    knob ("out",    "Out",    0.5f);

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key",
            StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale",
            StringArray { "Minor", "Major", "Chromatic" }, 0));
    return l;
}

MixityProcessor::MixityProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MIXITY", makeLayout())
{
}

bool MixityProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void MixityProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    ring.assign (8192, 0.f);
    tmp.assign (4096, 0.f);
    yin.assign (2048, 1.f);
    widx = 0;
    hopCount = 0;
    targetRatio = ratio = 1.f;

    for (int c = 0; c < 2; ++c)
    {
        shifter[c].prepare (sr);
        hpf[c].coefficients = dsp::IIR::Coefficients<float>::makeHighPass (sr, 90.f);
        hpf[c].reset();
        low[c].reset();
        high[c].reset();

        unsigned size = (unsigned) nextPowerOfTwo ((int) (sr * 2.5));
        dbuf[c].assign (size, 0.f);
        dmask = size - 1;
    }
    dw = 0;
    lastWarmth = lastAir = -1.f;

    dsp::ProcessSpec spec { sr, (uint32) jmax (samplesPerBlock, 4096), 2 };
    chorus.prepare (spec);
    flanger.prepare (spec);
    chorus.reset();
    flanger.reset();
    reverb.setSampleRate (sr);
    reverb.reset();

    dry.setSize (2, jmax (samplesPerBlock, 4096));
}

float MixityProcessor::detectPitch()
{
    const int W = 640;
    const int tauMax = jmin ((int) (sr / 85.0), 1200);
    const int tauMin = jmax (8, (int) (sr / 900.0));
    const int N = W + tauMax;

    for (int i = 0; i < N; ++i)
        tmp[(size_t) i] = ring[(widx - (unsigned) N + (unsigned) i) & 8191u];

    float energy = 0.f;
    for (int i = N - W; i < N; ++i) energy += tmp[(size_t) i] * tmp[(size_t) i];
    if (std::sqrt (energy / (float) W) < 0.004f) return 0.f;

    yin[0] = 1.f;
    float running = 0.f;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        float sum = 0.f;
        for (int j = 0; j < W; ++j)
        {
            float d = tmp[(size_t) j] - tmp[(size_t) (j + tau)];
            sum += d * d;
        }
        running += sum;
        yin[(size_t) tau] = running > 0.f ? sum * (float) tau / running : 1.f;
    }

    int tau = tauMin;
    while (tau < tauMax)
    {
        if (yin[(size_t) tau] < 0.15f)
        {
            while (tau + 1 < tauMax && yin[(size_t) tau + 1] < yin[(size_t) tau]) ++tau;
            float x0 = yin[(size_t) tau - 1], x1 = yin[(size_t) tau], x2 = yin[(size_t) tau + 1];
            float den = x0 - 2.f * x1 + x2;
            float shift = std::abs (den) > 1e-9f ? 0.5f * (x0 - x2) / den : 0.f;
            return (float) sr / ((float) tau + jlimit (-1.f, 1.f, shift));
        }
        ++tau;
    }
    return 0.f;
}

void MixityProcessor::analyse (int key, int scale, float amount)
{
    static const bool minorS[12] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 };
    static const bool majorS[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 };

    float f = detectPitch();
    if (f <= 0.f) { targetRatio = 1.f; return; }

    float m = 69.f + 12.f * std::log2 (f / 440.f);
    int base = (int) std::round (m);
    float best = m, bestD = 1e9f;
    for (int n = base - 6; n <= base + 6; ++n)
    {
        int deg = ((n - key) % 12 + 12) % 12;
        bool ok = scale == 2 ? true : (scale == 0 ? minorS[deg] : majorS[deg]);
        if (! ok) continue;
        float d = std::abs ((float) n - m);
        if (d < bestD) { bestD = d; best = (float) n; }
    }
    targetRatio = jlimit (0.5f, 2.f, std::pow (2.f, amount * (best - m) / 12.f));
}

void MixityProcessor::processBlock (AudioBuffer<float>& buf, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buf.getNumSamples();
    if (buf.getNumChannels() < 2 || n == 0) return;

    auto get = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    const float tune = get ("tune"), grit = get ("grit"), warmth = get ("warmth"), air = get ("air");
    const float wobble = get ("wobble"), jet = get ("jet"), echo = get ("echo"), space = get ("space");
    const float mix = get ("mix"), outP = get ("out");
    const int key = (int) get ("key"), scale = (int) get ("scale");

    dry.setSize (2, n, false, false, true);
    dry.copyFrom (0, 0, buf, 0, 0, n);
    dry.copyFrom (1, 0, buf, 1, 0, n);

    float* ch[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };

    if (warmth != lastWarmth || air != lastAir)
    {
        auto lc = dsp::IIR::Coefficients<float>::makeLowShelf  (sr, 250.f,  0.7f, Decibels::decibelsToGain (warmth * 8.f));
        auto hc = dsp::IIR::Coefficients<float>::makeHighShelf (sr, 8000.f, 0.7f, Decibels::decibelsToGain (air * 10.f));
        for (int c = 0; c < 2; ++c) { low[c].coefficients = lc; high[c].coefficients = hc; }
        lastWarmth = warmth; lastAir = air;
    }

    // ---- autotune + grit + EQ ----
    const float amount = jlimit (0.f, 1.f, tune * 1.25f);
    const float tMs = 120.f * std::pow (0.01f, tune);
    const float coef = 1.f - std::exp (-1.f / (tMs * 0.001f * (float) sr));
    const bool tuneOn = amount > 0.01f;
    const float drive = 1.f + grit * 14.f;
    const float comp = 1.f / (1.f + grit * 3.f);
    const int hop = 512;

    for (int i = 0; i < n; ++i)
    {
        ring[widx & 8191u] = 0.5f * (ch[0][i] + ch[1][i]);
        ++widx;

        if (tuneOn)
        {
            if (++hopCount >= hop) { hopCount = 0; analyse (key, scale, amount); }
        }
        else targetRatio = 1.f;

        ratio += coef * (targetRatio - ratio);

        for (int c = 0; c < 2; ++c)
        {
            float x = ch[c][i];
            if (tuneOn) x = shifter[c].process (x, ratio);
            if (grit > 0.002f) x = std::tanh (x * drive) * comp;
            x = hpf[c].processSample (x);
            x = low[c].processSample (x);
            x = high[c].processSample (x);
            ch[c][i] = x;
        }
    }

    // ---- chorus + flanger ----
    chorus.setRate (0.9f);  chorus.setDepth (0.4f);  chorus.setCentreDelay (18.f);
    chorus.setFeedback (0.f); chorus.setMix (wobble * 0.7f);
    flanger.setRate (0.25f); flanger.setDepth (0.8f); flanger.setCentreDelay (2.5f);
    flanger.setFeedback (0.6f); flanger.setMix (jet * 0.7f);
    {
        dsp::AudioBlock<float> block (buf);
        dsp::ProcessContextReplacing<float> ctx (block);
        chorus.process (ctx);
        flanger.process (ctx);
    }

    // ---- ping-pong delay (dotted 1/8 synced to FL tempo) ----
    double bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm())
                if (*b > 20.0) bpm = *b;
    const int ds = jlimit (1, (int) dmask - 1, (int) (sr * 60.0 / bpm * 0.75));
    const float fb = 0.25f + 0.45f * echo;
    const float send = echo * 0.7f;

    for (int i = 0; i < n; ++i)
    {
        float dL = dbuf[0][(dw - (unsigned) ds) & dmask];
        float dR = dbuf[1][(dw - (unsigned) ds) & dmask];
        float mono = 0.5f * (ch[0][i] + ch[1][i]);
        dbuf[0][dw & dmask] = mono + dR * fb;
        dbuf[1][dw & dmask] = dL * fb;
        ++dw;
        ch[0][i] += dL * send;
        ch[1][i] += dR * send;
    }

    // ---- reverb ----
    Reverb::Parameters rp;
    rp.roomSize = 0.6f + 0.35f * space;
    rp.damping = 0.4f;
    rp.wetLevel = space * 0.33f;
    rp.dryLevel = 0.5f;
    rp.width = 1.f;
    rp.freezeMode = 0.f;
    reverb.setParameters (rp);
    reverb.processStereo (ch[0], ch[1], n);

    // ---- mix / out / meter ----
    const float outGain = Decibels::decibelsToGain ((outP - 0.5f) * 24.f);
    float sumSq = 0.f;
    const float* d0 = dry.getReadPointer (0);
    const float* d1 = dry.getReadPointer (1);
    for (int i = 0; i < n; ++i)
    {
        ch[0][i] = (d0[i] * (1.f - mix) + ch[0][i] * mix) * outGain;
        ch[1][i] = (d1[i] * (1.f - mix) + ch[1][i] * mix) * outGain;
        sumSq += ch[0][i] * ch[0][i];
    }
    level.store (std::sqrt (sumSq / (float) n));
}

AudioProcessorEditor* MixityProcessor::createEditor() { return new MixityEditor (*this); }

void MixityProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void MixityProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (ValueTree::fromXml (*xml));
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MixityProcessor(); }
