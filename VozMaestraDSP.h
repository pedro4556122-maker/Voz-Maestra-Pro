#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <atomic>

class VozMaestraDSP
{
public:
    static constexpr int fftOrder = 11; // 2048
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int numBins = fftSize / 2 + 1;
    static constexpr int hopSize = fftSize / 4; // 512

    VozMaestraDSP()
        : forwardFFT(fftOrder),
          window(fftSize, juce::dsp::WindowingFunction<float>::hann)
    {
    }

    void prepare(double sampleRate, int samplesPerBlock, int numChannels)
    {
        sr = sampleRate;
        channels = std::max(1, numChannels);

        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(samplesPerBlock), static_cast<juce::uint32>(channels) };

        hpf.prepare(spec);
        bodyEq.prepare(spec);
        harshDetector.prepare(spec);
        harshCutEq.prepare(spec);
        presenceEq.prepare(spec);
        airEq.prepare(spec);
        limiter.prepare(spec);

        limiter.setThreshold(-0.8f);
        limiter.setRelease(35.0f);

        channelStates.resize(channels);
        for (auto& st : channelStates)
            st.reset();

        compEnv.assign(channels, 0.0f);
        currentNoiseRedDb = 0.0f;
        currentHarshRedDb = 0.0f;
        currentCompRedDb = 0.0f;

        updateStaticFilters(95.0f, 1.0f, 2800.0f, 1.5f);
    }

    void triggerLearnNoise() { learnRequested.store(true); }
    void triggerClearNoise() { clearRequested.store(true); }

    void updateStaticFilters(float hpfFreq, float bodyDb, float presenceDb, float airDb)
    {
        if (sr <= 0.0) return;
        *hpf.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass(sr, juce::jlimit(30.0f, 240.0f, hpfFreq), 0.75f);
        *bodyEq.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(sr, 220.0f, 1.0f, juce::Decibels::decibelsToGain(bodyDb));
        *presenceEq.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(sr, 2900.0f, 1.15f, juce::Decibels::decibelsToGain(presenceDb));
        *airEq.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf(sr, 10500.0f, 0.75f, juce::Decibels::decibelsToGain(airDb));
    }

    void process(juce::AudioBuffer<float>& buffer,
                 float hpfFreq,
                 float noiseAmtPct,
                 float floorDb,
                 float harshFreq,
                 float harshThreshDb,
                 float harshMaxCutDb,
                 float compAmtPct,
                 float drivePct,
                 float bodyDb,
                 float presenceDb,
                 float airDb,
                 float mixPct,
                 float outGainDb)
    {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0) return;

        updateStaticFilters(hpfFreq, bodyDb, presenceDb, airDb);

        dryBuffer.setSize(numChannels, numSamples, false, false, true);
        for (int ch = 0; ch < numChannels; ++ch)
            dryBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);

        // 1. HPF + Cuerpo previo
        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);
        hpf.process(ctx);
        bodyEq.process(ctx);

        // 2. Sustracción espectral de ruido (FFT 2048, 75% overlap)
        const bool doLearn = learnRequested.exchange(false);
        const bool doClear = clearRequested.exchange(false);
        const float noiseAmt = juce::jlimit(0.0f, 1.0f, noiseAmtPct * 0.01f);
        const float floorGain = juce::Decibels::decibelsToGain(floorDb);

        float sumNoiseRed = 0.0f;
        int noiseFrames = 0;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& st = channelStates[ch % static_cast<int>(channelStates.size())];
            if (doClear) st.clearProfile();

            float* data = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                st.inputFifo[st.fifoWritePos] = data[i];
                st.fifoWritePos = (st.fifoWritePos + 1) % fftSize;
                st.samplesSinceHop++;

                if (st.samplesSinceHop >= hopSize)
                {
                    st.samplesSinceHop = 0;
                    processSpectralFrame(st, noiseAmt, floorGain, doLearn, sumNoiseRed, noiseFrames);
                }

                data[i] = st.outputAccum[st.accumReadPos] * 1.5f;
                st.outputAccum[st.accumReadPos] = 0.0f;
                st.accumReadPos = (st.accumReadPos + 1) % fftSize;
            }
        }

        if (noiseFrames > 0)
            currentNoiseRedDb = currentNoiseRedDb * 0.75f + (sumNoiseRed / static_cast<float>(noiseFrames)) * 0.25f;

        // 3. Atenuador dinámico anti-chillido
        detectBuffer.setSize(numChannels, numSamples, false, false, true);
        for (int ch = 0; ch < numChannels; ++ch)
            detectBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);

        *harshDetector.state = *juce::dsp::IIR::Coefficients<float>::makeBandPass(sr, juce::jlimit(1600.0f, 6800.0f, harshFreq), 2.5f);
        juce::dsp::AudioBlock<float> detBlock(detectBuffer);
        juce::dsp::ProcessContextReplacing<float> detCtx(detBlock);
        harshDetector.process(detCtx);

        float peakHarsh = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peakHarsh = std::max(peakHarsh, detectBuffer.getMagnitude(ch, 0, numSamples));

        const float harshDb = juce::Decibels::gainToDecibels(peakHarsh + 1e-6f);
        const float overHarsh = std::max(0.0f, harshDb - harshThreshDb);
        const float targetHarshCut = -std::min(harshMaxCutDb, overHarsh * 1.3f);
        currentHarshRedDb = currentHarshRedDb * 0.7f + targetHarshCut * 0.3f;

        *harshCutEq.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(
            sr, juce::jlimit(1600.0f, 6800.0f, harshFreq), 2.5f, juce::Decibels::decibelsToGain(currentHarshRedDb));
        harshCutEq.process(ctx);

        // 4. Compresión rápida de ataque + saturación armónica suave
        const float compAmt = juce::jlimit(0.0f, 1.0f, compAmtPct * 0.01f);
        const float drive = 1.0f + juce::jlimit(0.0f, 1.0f, drivePct * 0.01f) * 3.5f;
        const float atk = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.0012f));
        const float rel = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.065f));

        float maxCompRed = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                peak = std::max(peak, std::abs(buffer.getSample(ch, i)));

            float& env = compEnv[0];
            env += (peak - env) * (peak > env ? atk : rel);
            float over = std::max(0.0f, env - 0.18f);
            float gain = 1.0f / (1.0f + over * compAmt * 10.0f);
            maxCompRed = std::max(maxCompRed, 1.0f - gain);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                float s = buffer.getSample(ch, i) * gain;
                if (drive > 1.01f)
                    s = std::tanh(s * drive) / std::tanh(drive);
                buffer.setSample(ch, i, s);
            }
        }
        currentCompRedDb = currentCompRedDb * 0.7f + (-juce::Decibels::gainToDecibels(std::max(0.05f, 1.0f - maxCompRed))) * 0.3f;

        // 5. Presencia + Aire + Mezcla paralela + Limitador
        presenceEq.process(ctx);
        airEq.process(ctx);

        const float wet = juce::jlimit(0.0f, 1.0f, mixPct * 0.01f);
        const float outGain = juce::Decibels::decibelsToGain(outGainDb);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* w = buffer.getWritePointer(ch);
            const float* d = dryBuffer.getReadPointer(ch);
            for (int i = 0; i < numSamples; ++i)
                w[i] = (d[i] * (1.0f - wet) + w[i] * wet) * outGain;
        }

        limiter.process(ctx);
    }

    float getNoiseReductionDb() const noexcept { return currentNoiseRedDb; }
    float getHarshReductionDb() const noexcept { return currentHarshRedDb; }
    float getCompReductionDb() const noexcept { return currentCompRedDb; }
    bool hasProfile() const noexcept { return !channelStates.empty() && channelStates[0].profileFrames > 0; }

private:
    struct ChannelState
    {
        std::array<float, fftSize> inputFifo{};
        std::array<float, fftSize * 2> fftData{};
        std::array<float, fftSize> outputAccum{};
        std::array<float, numBins> noiseMag{};
        std::array<float, numBins> prevGain{};
        std::array<float, numBins> smoothedMag{};

        int fifoWritePos = 0;
        int accumReadPos = 0;
        int samplesSinceHop = 0;
        int profileFrames = 0;

        void reset()
        {
            inputFifo.fill(0.0f);
            fftData.fill(0.0f);
            outputAccum.fill(0.0f);
            smoothedMag.fill(0.0f);
            prevGain.fill(1.0f);
            fifoWritePos = 0;
            accumReadPos = 0;
            samplesSinceHop = 0;
            clearProfile();
        }

        void clearProfile()
        {
            noiseMag.fill(1e-6f);
            profileFrames = 0;
        }
    };

    void processSpectralFrame(ChannelState& st, float noiseAmt, float floorGain, bool captureNoise, float& sumRed, int& count)
    {
        for (int i = 0; i < fftSize; ++i)
            st.fftData[i] = st.inputFifo[(st.fifoWritePos + i) % fftSize];
        std::fill(st.fftData.begin() + fftSize, st.fftData.end(), 0.0f);

        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);
        forwardFFT.performRealOnlyForwardTransform(st.fftData.data(), true);

        const float binHz = static_cast<float>(sr) / static_cast<float>(fftSize);
        float vocalSum = 0.0f;
        int vocalCount = 0;
        for (int b = 1; b < numBins; ++b)
        {
            float hz = b * binHz;
            if (hz >= 180.0f && hz <= 3800.0f)
            {
                float re = st.fftData[2 * b];
                float im = st.fftData[2 * b + 1];
                vocalSum += std::sqrt(re * re + im * im);
                vocalCount++;
            }
        }
        const bool voiceActive = (vocalCount > 0 ? vocalSum / vocalCount : 0.0f) > 0.018f;

        float avgGain = 1.0f;
        for (int b = 0; b < numBins; ++b)
        {
            float hz = b * binHz;
            float re = st.fftData[2 * b];
            float im = st.fftData[2 * b + 1];
            float mag = std::sqrt(re * re + im * im) + 1e-9f;

            st.smoothedMag[b] = st.smoothedMag[b] * 0.55f + mag * 0.45f;

            if (captureNoise)
            {
                float alpha = st.profileFrames == 0 ? 1.0f : 0.25f;
                st.noiseMag[b] = st.noiseMag[b] * (1.0f - alpha) + mag * alpha;
            }
            else if (!voiceActive)
            {
                float alpha = st.profileFrames < 10 ? 0.2f : 0.015f;
                st.noiseMag[b] = std::min(st.noiseMag[b] * (1.0f - alpha) + mag * alpha, st.noiseMag[b] * 1.15f + 1e-7f);
            }

            float overSub = 1.0f + noiseAmt * 2.2f;
            if (voiceActive && hz >= 220.0f && hz <= 4200.0f)
                overSub *= 0.65f;

            float clean = std::max(0.0f, st.smoothedMag[b] - overSub * st.noiseMag[b]);
            float targetGain = juce::jlimit(voiceActive ? std::max(floorGain, 0.14f) : floorGain, 1.0f, clean / st.smoothedMag[b]);

            float g = st.prevGain[b] * 0.55f + targetGain * 0.45f;
            st.prevGain[b] = g;

            st.fftData[2 * b] = re * g;
            st.fftData[2 * b + 1] = im * g;
            avgGain += g;
        }

        if (captureNoise || !voiceActive)
            st.profileFrames = std::min(st.profileFrames + 1, 64);

        avgGain /= static_cast<float>(numBins);
        sumRed += juce::Decibels::gainToDecibels(juce::jlimit(0.001f, 1.0f, avgGain));
        count++;

        forwardFFT.performRealOnlyInverseTransform(st.fftData.data());
        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);

        for (int i = 0; i < fftSize; ++i)
            st.outputAccum[(st.accumReadPos + i) % fftSize] += st.fftData[i];
    }

    double sr = 48000.0;
    int channels = 2;
    float currentNoiseRedDb = 0.0f;
    float currentHarshRedDb = 0.0f;
    float currentCompRedDb = 0.0f;

    juce::dsp::FFT forwardFFT;
    juce::dsp::WindowingFunction<float> window;
    std::vector<ChannelState> channelStates;
    std::vector<float> compEnv;
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> detectBuffer;

    std::atomic<bool> learnRequested{ false };
    std::atomic<bool> clearRequested{ false };

    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    Filter hpf, bodyEq, harshDetector, harshCutEq, presenceEq, airEq;
    juce::dsp::Limiter<float> limiter;
};
