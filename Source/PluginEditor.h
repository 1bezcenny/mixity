#pragma once
#include "PluginProcessor.h"

using namespace juce;

struct MixityLook : public LookAndFeel_V4
{
    Colour yellow { 0xffffd60a };

    MixityLook()
    {
        setColour (ComboBox::backgroundColourId, Colour (0xff2a1f4a));
        setColour (ComboBox::textColourId, Colours::white);
        setColour (ComboBox::outlineColourId, yellow);
        setColour (ComboBox::arrowColourId, yellow);
        setColour (PopupMenu::backgroundColourId, Colour (0xff1c1433));
        setColour (PopupMenu::textColourId, Colours::white);
        setColour (PopupMenu::highlightedBackgroundColourId, yellow);
        setColour (PopupMenu::highlightedTextColourId, Colours::black);
    }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, Slider&) override
    {
        auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.f);
        float r = jmin (b.getWidth(), b.getHeight()) / 2.f;
        auto c = b.getCentre();

        Path track;
        track.addCentredArc (c.x, c.y, r, r, 0.f, start, end, true);
        g.setColour (Colour (0xff3a2f55));
        g.strokePath (track, PathStrokeType (6.f, PathStrokeType::curved, PathStrokeType::rounded));

        float a = start + pos * (end - start);
        Path val;
        val.addCentredArc (c.x, c.y, r, r, 0.f, start, a, true);
        g.setColour (yellow);
        g.strokePath (val, PathStrokeType (6.f, PathStrokeType::curved, PathStrokeType::rounded));

        float kr = r * 0.66f;
        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillEllipse (c.x - kr + 2.f, c.y - kr + 3.f, kr * 2.f, kr * 2.f);
        g.setColour (yellow);
        g.fillEllipse (c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
        g.setColour (Colour (0xff1b1200));
        g.drawEllipse (c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 3.f);

        Path p;
        p.addRoundedRectangle (-2.5f, -kr * 0.9f, 5.f, kr * 0.5f, 2.f);
        g.fillPath (p, AffineTransform::rotation (a).translated (c.x, c.y));
    }
};

class MixityEditor : public AudioProcessorEditor, private Timer
{
public:
    explicit MixityEditor (MixityProcessor& p) : AudioProcessorEditor (&p), proc (p)
    {
        setLookAndFeel (&look);
        setSize (780, 470);

        static const char* ids[10] = { "tune", "grit", "warmth", "air", "wobble", "jet", "echo", "space", "mix", "out" };
        for (int i = 0; i < 10; ++i)
        {
            auto& k = knobs[i];
            k.s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            k.s.setTextBoxStyle (Slider::TextBoxBelow, false, 60, 16);
            k.s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
            k.s.textFromValueFunction = [] (double v) { return String (roundToInt (v * 100.0)); };
            k.s.setColour (Slider::textBoxTextColourId, Colours::white);
            k.s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            addAndMakeVisible (k.s);
            k.a = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ids[i], k.s);
        }

        keyBox.addItemList (proc.apvts.getParameter ("key")->getAllValueStrings(), 1);
        scaleBox.addItemList (proc.apvts.getParameter ("scale")->getAllValueStrings(), 1);
        addAndMakeVisible (keyBox);
        addAndMakeVisible (scaleBox);
        keyA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "key", keyBox);
        scaleA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "scale", scaleBox);

        startTimerHz (30);
    }

    ~MixityEditor() override { setLookAndFeel (nullptr); }

    void paint (Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill (ColourGradient (Colour (0xff1a1230), 0.f, 0.f, Colour (0xff08050f), 0.f, b.getHeight(), false));
        g.fillAll();

        g.setColour (Colour (0x14ffd60a));
        for (int x = 0; x < getWidth(); x += 30) g.drawVerticalLine (x, 0.f, b.getHeight());
        for (int y = 0; y < getHeight(); y += 30) g.drawHorizontalLine (y, 0.f, b.getWidth());

        g.setColour (look.yellow);
        g.setFont (FontOptions (52.f, Font::bold));
        g.drawText ("MIXITY", 270, 10, 320, 56, Justification::centredLeft);
        g.setFont (FontOptions (15.f, Font::plain));
        g.setColour (Colour (0xffb9a8ff));
        g.drawText ("by wrthl3ss  //  underground vocal toolkit", 272, 62, 460, 20, Justification::centredLeft);

        drawFace (g, Rectangle<float> (25.f, 100.f, 210.f, 210.f));
        drawBubble (g);

        g.setFont (FontOptions (13.f, Font::bold));
        g.setColour (Colours::white);
        g.drawText ("KEY", keyLabelR, Justification::centredRight);
        g.drawText ("SCALE", scaleLabelR, Justification::centredRight);

        static const char* names[10] = { "TUNE", "GRIT", "WARMTH", "AIR", "WOBBLE", "JET", "ECHO", "SPACE", "MIX", "OUT" };
        static const char* subs[10]  = { "autotune", "crunch", "low end", "shine", "chorus", "flanger", "delay", "reverb", "dry / wet", "volume" };
        for (int i = 0; i < 10; ++i)
        {
            g.setColour (look.yellow);
            g.setFont (FontOptions (16.f, Font::bold));
            g.drawText (names[i], labelRects[i].removeFromTop (18), Justification::centred);
            g.setColour (Colour (0xffb9a8ff));
            g.setFont (FontOptions (12.f, Font::plain));
            g.drawText (subs[i], labelRects[i], Justification::centredTop);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedLeft (270).withTrimmedRight (20);
        area.removeFromTop (92);
        auto top = area.removeFromTop (34);
        keyLabelR = top.removeFromLeft (40);
        top.removeFromLeft (6);
        keyBox.setBounds (top.removeFromLeft (80));
        top.removeFromLeft (20);
        scaleLabelR = top.removeFromLeft (56);
        top.removeFromLeft (6);
        scaleBox.setBounds (top.removeFromLeft (120));
        area.removeFromTop (8);

        const int cw = area.getWidth() / 5, rh = area.getHeight() / 2;
        for (int i = 0; i < 10; ++i)
        {
            auto cell = Rectangle<int> (area.getX() + (i % 5) * cw, area.getY() + (i / 5) * rh, cw, rh);
            labelRects[i] = cell.removeFromTop (36);
            knobs[i].s.setBounds (cell.reduced (2));
        }
    }

private:
    struct Knob
    {
        Slider s;
        std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> a;
    };

    void timerCallback() override
    {
        float l = proc.level.load();
        level += 0.3f * (jlimit (0.f, 1.f, l * 3.f) - level);
        phase += 0.12f;
        if (blink > 0) --blink;
        else if (++blinkTimer > 110) { blinkTimer = 0; blink = 4; }
        repaint();
    }

    void drawFace (Graphics& g, Rectangle<float> r)
    {
        const float tune = proc.apvts.getRawParameterValue ("tune")->load();
        r.translate (0.f, std::sin (phase) * (2.f + level * 8.f));

        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillEllipse (r.translated (7.f, 9.f));
        g.setGradientFill (ColourGradient (Colour (0xffffe96a), r.getX() + r.getWidth() * 0.3f, r.getY() + r.getHeight() * 0.2f,
                                           Colour (0xffffb300), r.getRight(), r.getBottom(), true));
        g.fillEllipse (r);
        g.setColour (Colour (0xff1b1200));
        g.drawEllipse (r, 5.f);

        auto c = r.getCentre();
        float s = r.getWidth();

        float ew = s * 0.11f, eh = blink > 0 ? s * 0.03f : s * 0.18f, ey = c.y - s * 0.1f;
        for (int side = -1; side <= 1; side += 2)
        {
            Rectangle<float> e (c.x + (float) side * s * 0.2f - ew / 2.f, ey - eh / 2.f, ew, eh);
            g.setColour (Colour (0xff1b1200));
            g.fillEllipse (e);
            if (blink == 0)
            {
                g.setColour (Colours::white);
                g.fillEllipse (e.getX() + ew * 0.25f, e.getY() + eh * 0.12f, ew * 0.35f, ew * 0.35f);
            }
            g.setColour (Colour (0x66ff5a7a));
            g.fillEllipse (c.x + (float) side * s * 0.33f - s * 0.06f, c.y + s * 0.08f, s * 0.12f, s * 0.08f);
        }

        float smile = s * (0.06f + 0.05f * tune) + level * s * 0.12f;
        Path mouth;
        float my = c.y + s * 0.14f;
        mouth.startNewSubPath (c.x - s * 0.22f, my);
        mouth.quadraticTo (c.x, my + smile * 2.f, c.x + s * 0.22f, my);
        g.setColour (Colour (0xff1b1200));
        g.strokePath (mouth, PathStrokeType (s * 0.035f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void drawBubble (Graphics& g)
    {
        const float tune = proc.apvts.getRawParameterValue ("tune")->load();
        String msg = tune > 0.85f ? "TUNE MAXED. u r a robot now :)"
                   : tune > 0.4f  ? "turn the dials, i got u!"
                                  : "dont be shy, crank TUNE :)";
        auto r = Rectangle<float> (20.f, 350.f, 230.f, 70.f);
        g.setColour (look.yellow);
        g.fillRoundedRectangle (r, 18.f);
        g.setColour (Colour (0xff1b1200));
        g.drawRoundedRectangle (r, 18.f, 3.f);
        g.setFont (FontOptions (16.f, Font::bold));
        g.drawFittedText (msg, r.reduced (14.f, 8.f).toNearestInt(), Justification::centred, 2);
    }

    MixityProcessor& proc;
    MixityLook look;
    Knob knobs[10];
    ComboBox keyBox, scaleBox;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> keyA, scaleA;
    Rectangle<int> labelRects[10], keyLabelR, scaleLabelR;
    float level = 0.f, phase = 0.f;
    int blink = 0, blinkTimer = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixityEditor)
};
