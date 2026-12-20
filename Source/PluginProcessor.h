#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

// Simple two-tap delay-line pitch shifter (crunchy on purpose, great for hard autotune)
struct Shifter
{
    std::vector<float> buf;
    unsigned w = 0, mask = 0;
    float phase = 0.f, win = 1000.f;

    void prepare (double sr)
    {
        unsigned size = (unsigned) juce::nextPowerOfTwo ((int) (sr * 0.25));
        buf.assign (size, 0.f);
        mask = size - 1;
        w = 0;
        phase = 0.f;
        win = (float) (sr * 0.03);
    }

    float read (float d) const
    {
        float pos = (float) w - d;
        while (pos < 0.f) pos += (float) (mask + 1);
        unsigned i0 = (unsigned) pos;
        float f = pos - (float) i0;
        float a = buf[i0 & mask], b = buf[(i0 + 1) & mask];
        return a + (b - a) * f;
    }

    float process (float x, float ratio)
    {
        buf[w & mask] = x;
        ++w;
        phase += (1.f - ratio) / win;
        phase -= std::floor (phase);
        float p2 = phase + 0.5f;
        p2 -= std::floor (p2);
        float s1 = std::sin (juce::MathConstants<float>::pi * phase);
        float s2 = std::sin (juce::MathConstants<float>::pi * p2);
        return read (phase * win + 2.f) * s1 * s1 + read (p2 * win + 2.f) * s2 * s2;
    }
};

class MixityProcessor : public juce::AudioProcessor
{
public:
    MixityProcessor();
    ~MixityProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Mixity"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> level { 0.f };

private:
    float detectPitch();
    void analyse (int key, int scale, float amount);

    double sr = 44100.0;

    // pitch detection
    std::vector<float> ring, tmp, yin;
    unsigned widx = 0;
    int hopCount = 0;
    float targetRatio = 1.f, ratio = 1.f;
    Shifter shifter[2];

    // EQ
    juce::dsp::IIR::Filter<float> hpf[2], low[2], high[2];
    float lastWarmth = -1.f, lastAir = -1.f;

    // fx
    juce::dsp::Chorus<float> chorus, flanger;
    juce::Reverb reverb;
    std::vector<float> dbuf[2];
    unsigned dw = 0, dmask = 0;

    juce::AudioBuffer<float> dry;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixityProcessor)
};
