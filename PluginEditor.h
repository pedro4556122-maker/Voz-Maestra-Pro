#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "PluginProcessor.h"

class VozMaestraEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VozMaestraEditor(VozMaestraProcessor&);
    ~VozMaestraEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    VozMaestraProcessor& processor;

    struct KnobItem
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    std::array<KnobItem, 13> knobs;
    juce::TextButton learnButton { "Aprender Ruido" };
    juce::TextButton clearButton { "Limpiar Perfil" };

    float noiseRed = 0.0f;
    float harshRed = 0.0f;
    float compRed = 0.0f;
    bool hasProf = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VozMaestraEditor)
};
