#include "PluginProcessor.h"
#include "PluginEditor.h"

VozMaestraProcessor::VozMaestraProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout VozMaestraProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>("hpfFreq", "Corte Graves (Hz)", 30.0f, 220.0f, 95.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("noiseAmt", "Limpieza Ruido (%)", 0.0f, 100.0f, 85.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("floorDb", "Piso Ruido (dB)", -90.0f, -24.0f, -68.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("harshFreq", "Frec. Chillona (Hz)", 1600.0f, 6800.0f, 3400.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("harshThresh", "Umbral Chillido (dB)", -42.0f, -6.0f, -24.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("harshCut", "Atenuacion Max (dB)", 0.0f, 14.0f, 7.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("compAmt", "Pegada Comp (%)", 0.0f, 100.0f, 55.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("driveAmt", "Saturacion (%)", 0.0f, 100.0f, 30.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("bodyDb", "Cuerpo 220Hz (dB)", -6.0f, 6.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("presenceDb", "Claridad 2.9kHz (dB)", -4.0f, 6.0f, 1.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("airDb", "Aire 10.5kHz (dB)", -4.0f, 6.0f, 1.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("mixPct", "Mezcla (%)", 0.0f, 100.0f, 100.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("outGainDb", "Salida (dB)", -12.0f, 12.0f, 0.0f));

    return { params.begin(), params.end() };
}

void VozMaestraProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    dsp.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
}

void VozMaestraProcessor::releaseResources() {}

bool VozMaestraProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == mainOut;
}

void VozMaestraProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    dsp.process(
        buffer,
        apvts.getRawParameterValue("hpfFreq")->load(),
        apvts.getRawParameterValue("noiseAmt")->load(),
        apvts.getRawParameterValue("floorDb")->load(),
        apvts.getRawParameterValue("harshFreq")->load(),
        apvts.getRawParameterValue("harshThresh")->load(),
        apvts.getRawParameterValue("harshCut")->load(),
        apvts.getRawParameterValue("compAmt")->load(),
        apvts.getRawParameterValue("driveAmt")->load(),
        apvts.getRawParameterValue("bodyDb")->load(),
        apvts.getRawParameterValue("presenceDb")->load(),
        apvts.getRawParameterValue("airDb")->load(),
        apvts.getRawParameterValue("mixPct")->load(),
        apvts.getRawParameterValue("outGainDb")->load()
    );
}

void VozMaestraProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void VozMaestraProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* VozMaestraProcessor::createEditor()
{
    return new VozMaestraEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VozMaestraProcessor();
}
