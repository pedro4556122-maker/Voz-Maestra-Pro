#include "PluginEditor.h"

VozMaestraEditor::VozMaestraEditor(VozMaestraProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    struct ParamMeta { const char* id; const char* title; };
    const std::array<ParamMeta, 13> meta {{
        { "hpfFreq",     "HPF (Hz)" },
        { "noiseAmt",    "Ruido %" },
        { "floorDb",     "Piso dB" },
        { "harshFreq",   "Chillido Hz" },
        { "harshThresh", "Umbral dB" },
        { "harshCut",    "Corte Max" },
        { "compAmt",     "Pegada %" },
        { "driveAmt",    "Saturacion" },
        { "bodyDb",      "Cuerpo" },
        { "presenceDb",  "Claridad" },
        { "airDb",       "Aire" },
        { "mixPct",      "Mezcla %" },
        { "outGainDb",   "Salida dB" }
    }};

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& item = knobs[i];
        item.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        item.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 68, 18);
        item.slider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xff38bdf8));
        item.slider.setColour(juce::Slider::thumbColourId, juce::Colour(0xfff8fafc));
        addAndMakeVisible(item.slider);

        item.label.setText(meta[i].title, juce::dontSendNotification);
        item.label.setJustificationType(juce::Justification::centred);
        item.label.setColour(juce::Label::textColourId, juce::Colour(0xffe2e8f0));
        addAndMakeVisible(item.label);

        item.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.apvts, meta[i].id, item.slider);
    }

    learnButton.onClick = [this]() { processor.learnNoise(); };
    clearButton.onClick = [this]() { processor.clearNoise(); };
    addAndMakeVisible(learnButton);
    addAndMakeVisible(clearButton);

    setSize(820, 440);
    startTimerHz(24);
}

void VozMaestraEditor::timerCallback()
{
    noiseRed = processor.getNoiseRedDb();
    harshRed = processor.getHarshRedDb();
    compRed = processor.getCompRedDb();
    hasProf = processor.hasProfile();
    repaint();
}

void VozMaestraEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff090d16));

    g.setColour(juce::Colour(0xff1e293b));
    g.fillRoundedRectangle(16.0f, 12.0f, static_cast<float>(getWidth() - 32), 54.0f, 8.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("VOZ MAESTRA PRO  |  Suite Vocal Completa", 28, 18, 420, 40, juce::Justification::centredLeft);

    g.setFont(juce::FontOptions(12.0f));
    g.setColour(hasProf ? juce::Colour(0xff4ade80) : juce::Colour(0xfffbbf24));
    g.drawText(hasProf ? "Perfil listo" : "Auto-ruido", getWidth() - 360, 16, 330, 18, juce::Justification::centredRight);

    g.setColour(juce::Colour(0xffcbd5e1));
    g.drawText("NR: " + juce::String(noiseRed, 1) + " dB  |  De-Harsh: " + juce::String(harshRed, 1) + " dB  |  Comp: " + juce::String(compRed, 1) + " dB",
               getWidth() - 420, 38, 390, 18, juce::Justification::centredRight);
}

void VozMaestraEditor::resized()
{
    const int cols = 5;
    const int rows = 3;
    const int marginX = 20;
    const int startY = 80;
    const int bottomH = 44;
    const int cellW = (getWidth() - marginX * 2) / cols;
    const int cellH = (getHeight() - startY - bottomH - 20) / rows;

    for (int i = 0; i < static_cast<int>(knobs.size()); ++i)
    {
        const int r = i / cols;
        const int c = i % cols;
        const int x = marginX + c * cellW;
        const int y = startY + r * cellH;

        knobs[i].label.setBounds(x, y, cellW, 18);
        knobs[i].slider.setBounds(x + 8, y + 20, cellW - 16, cellH - 24);
    }

    const int btnY = getHeight() - bottomH - 8;
    learnButton.setBounds(20, btnY, 160, 34);
    clearButton.setBounds(192, btnY, 150, 34);
}
