#include "FxChain.h"

namespace {
float onePoleCoef(float hz, double sr) { return 1.0f - std::exp(-juce::MathConstants<float>::twoPi * juce::jlimit(10.0f, 20000.0f, hz) / (float) sr); }
float readFrac(const std::vector<float>& b, int pos, float delay) {
    const int size = (int) b.size();
    float r = (float) pos - delay; while (r < 0) r += (float) size;
    const int i0 = (int) r; const float f = r - (float) i0;
    return b[(size_t) (i0 % size)] * (1.0f - f) + b[(size_t) ((i0 + 1) % size)] * f;
}
}

void FxChain::prepare(double sampleRate, int maximumBlockSize) {
    sr = sampleRate > 1.0 ? sampleRate : 44100.0;
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax(1, maximumBlockSize), 2 };
    hp.prepare(spec); lp.prepare(spec);
    hp.setType(juce::dsp::StateVariableTPTFilterType::highpass);
    lp.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    comp.prepare(spec); comp.setRelease(120.0f);
    reverb.setSampleRate(sr);
    for (int c = 0; c < 2; ++c) {
        chorusBuf[c].assign((size_t) (sr * 0.04) + 4, 0.0f);
        delayBuf[c].assign((size_t) (sr * 4.0) + 4, 0.0f);
        preBuf[c].assign((size_t) (sr * 0.12) + 4, 0.0f);
    }
    scratchSize = juce::jmax(1, maximumBlockSize);
    scratch.allocate((size_t) scratchSize * 2, true);
    reset();
}

void FxChain::reset() {
    hp.reset(); lp.reset(); comp.reset(); reverb.reset();
    for (int c = 0; c < 2; ++c) {
        std::fill(chorusBuf[c].begin(), chorusBuf[c].end(), 0.0f);
        std::fill(delayBuf[c].begin(), delayBuf[c].end(), 0.0f);
        std::fill(preBuf[c].begin(), preBuf[c].end(), 0.0f);
        delayLp[c] = monoHp[c] = monoX[c] = toneLp[c] = hold[c] = 0.0f;
    }
    holdCount = 0;
    grDb.store(0.0f);
}

void FxChain::process(juce::AudioBuffer<float>& buffer, int start, int n, const FxSettings& s, double bpm) {
    if (n <= 0 || buffer.getNumChannels() < 2) return;
    float* L = buffer.getWritePointer(0, start);
    float* R = buffer.getWritePointer(1, start);

    // ---- filter
    if (s.filterOn > 0.5f) {
        const float q = 0.707f + s.resonance * 5.0f;
        hp.setCutoffFrequency(juce::jlimit(20.0f, 4000.0f, s.highPass)); hp.setResonance(q);
        lp.setCutoffFrequency(juce::jlimit(200.0f, 20000.0f, juce::jmin(s.lowPass, (float) sr * 0.45f))); lp.setResonance(q);
        for (int i = 0; i < n; ++i) {
            L[i] = lp.processSample(0, hp.processSample(0, L[i]));
            R[i] = lp.processSample(1, hp.processSample(1, R[i]));
        }
    }
    // ---- saturation
    if (s.satOn > 0.5f && s.satMix > 0.0f) {
        const int satType = (int) s.satType;
        const float d = juce::jlimit(0.0f, 1.0f, s.drive);
        const float g = 1.0f + d * 14.0f;
        const float norm = 1.0f / std::tanh(g * 0.5f + 0.5f);
        const float toneA = onePoleCoef(2000.0f * std::pow(9.0f, s.satTone), sr);
        const float bits = std::pow(2.0f, 14.0f - d * 10.0f);
        const int downsample = 1 + (int) (d * 7.0f);
        for (int i = 0; i < n; ++i) {
            float x[2] { L[i], R[i] };
            for (int c = 0; c < 2; ++c) {
                float y = x[c];
                if (satType == 0) y = std::tanh(y * g * 0.5f + 0.0f) * norm * 0.9f;                    // tape: soft and round
                else if (satType == 1) { const float a = y * g * 0.5f; y = std::tanh(a + 0.25f * a * a) * norm * 0.85f; }   // tube: asymmetric, even harmonics
                else { if (holdCount == 0) hold[c] = std::round(y * bits) / bits; y = hold[c]; }          // bit: fewer bits, lower rate
                toneLp[c] += toneA * (y - toneLp[c]);
                x[c] = x[c] * (1.0f - s.satMix) + toneLp[c] * s.satMix;
            }
            if (satType == 2) holdCount = (holdCount + 1) % downsample;
            L[i] = x[0]; R[i] = x[1];
        }
    }
    // ---- compressor
    if (s.compOn > 0.5f) {
        comp.setThreshold(s.threshold); comp.setRatio(juce::jmax(1.0f, s.ratio)); comp.setAttack(juce::jmax(0.5f, s.attackMs));
        double inSum = 0, outSum = 0;
        const float makeup = juce::Decibels::decibelsToGain(s.makeup);
        for (int i = 0; i < n; ++i) {
            inSum += L[i] * L[i] + R[i] * R[i];
            const float l = comp.processSample(0, L[i]), r = comp.processSample(1, R[i]);
            outSum += l * l + r * r;
            L[i] = l * makeup; R[i] = r * makeup;
        }
        if (inSum > 1.0e-9) grDb.store(juce::jmin(0.0f, (float) (10.0 * std::log10((outSum + 1.0e-12) / inSum))));
        else grDb.store(0.0f);
    } else grDb.store(0.0f);
    // ---- stereo: chorus, width (M/S) and mono bass
    if (s.stereoOn > 0.5f) {
        const int size = (int) chorusBuf[0].size();
        const double rate = 0.6 / sr;
        const float monoA = onePoleCoef(s.monoBass, sr);
        for (int i = 0; i < n; ++i) {
            float l = L[i], r = R[i];
            if (s.chorus > 0.0f) {
                chorusBuf[0][(size_t) chorusPos] = l; chorusBuf[1][(size_t) chorusPos] = r;
                const float m = (float) std::sin(chorusPhase * juce::MathConstants<double>::twoPi);
                const float dl = (float) sr * (0.007f + 0.0025f * m), dr = (float) sr * (0.007f - 0.0025f * m);
                const float wl = readFrac(chorusBuf[0], chorusPos, dl), wr = readFrac(chorusBuf[1], chorusPos, dr);
                l += (wr - l) * s.chorus * 0.5f; r += (wl - r) * s.chorus * 0.5f;
                chorusPos = (chorusPos + 1) % size; chorusPhase += rate; if (chorusPhase >= 1.0) chorusPhase -= 1.0;
            }
            float mid = 0.5f * (l + r), side = 0.5f * (l - r) * s.width;
            // the low end of the side goes away: bass in mono
            monoX[0] += monoA * (side - monoX[0]); side -= monoX[0];
            L[i] = mid + side; R[i] = mid - side;
        }
    }
    // ---- delay (tempo-synced, optional ping-pong)
    if (s.delayOn > 0.5f && s.delayMix > 0.0f) {
        static constexpr float beats[] { 1.0f, 0.75f, 0.5f, 0.25f };
        const float target = (float) juce::jlimit(1.0, sr * 3.9, beats[juce::jlimit(0, 3, (int) s.delayTime)] * 60.0 / juce::jmax(30.0, bpm) * sr);
        const int size = (int) delayBuf[0].size();
        const float toneA = onePoleCoef(s.delayTone, sr);
        const float fb = juce::jlimit(0.0f, 0.92f, s.feedback);
        for (int i = 0; i < n; ++i) {
            delaySamplesNow += (target - delaySamplesNow) * 0.0005f;
            const float eL = readFrac(delayBuf[0], delayPos, delaySamplesNow), eR = readFrac(delayBuf[1], delayPos, delaySamplesNow);
            delayLp[0] += toneA * (eL - delayLp[0]); delayLp[1] += toneA * (eR - delayLp[1]);
            if (s.pingPong > 0.5f) { delayBuf[0][(size_t) delayPos] = 0.5f * (L[i] + R[i]) + delayLp[1] * fb; delayBuf[1][(size_t) delayPos] = delayLp[0] * fb; }
            else { delayBuf[0][(size_t) delayPos] = L[i] + delayLp[0] * fb; delayBuf[1][(size_t) delayPos] = R[i] + delayLp[1] * fb; }
            L[i] += eL * s.delayMix; R[i] += eR * s.delayMix;
            delayPos = (delayPos + 1) % size;
        }
    }
    // ---- reverb (pre-delay, then the room)
    if (s.reverbOn > 0.5f && s.reverbMix > 0.0f) {
        struct Room { float size, sizeRange, damp, width; };
        static constexpr Room rooms[] { { 0.30f, 0.25f, 0.55f, 0.7f }, { 0.60f, 0.30f, 0.45f, 1.0f }, { 0.50f, 0.30f, 0.15f, 1.0f }, { 0.85f, 0.13f, 0.35f, 1.0f } };
        const auto& room = rooms[juce::jlimit(0, 3, (int) s.reverbType)];
        juce::Reverb::Parameters p;
        p.roomSize = juce::jlimit(0.0f, 0.99f, room.size + room.sizeRange * s.size);
        p.damping = juce::jlimit(0.0f, 1.0f, room.damp + (0.5f - s.bright) * 0.6f);
        p.width = room.width; p.wetLevel = s.reverbMix; p.dryLevel = 0.0f; p.freezeMode = 0.0f;
        reverb.setParameters(p);
        if (n > scratchSize) { scratchSize = n; scratch.allocate((size_t) n * 2, true); }   // only if the host's block grew
        float* wl = scratch.get(); float* wr = scratch.get() + scratchSize;
        const int size = (int) preBuf[0].size();
        const float pre = juce::jlimit(0.0f, (float) size - 2.0f, s.preDelayMs * 0.001f * (float) sr);
        for (int i = 0; i < n; ++i) {
            preBuf[0][(size_t) prePos] = L[i]; preBuf[1][(size_t) prePos] = R[i];
            wl[i] = readFrac(preBuf[0], prePos, pre); wr[i] = readFrac(preBuf[1], prePos, pre);
            prePos = (prePos + 1) % size;
        }
        reverb.processStereo(wl, wr, n);
        for (int i = 0; i < n; ++i) { L[i] = L[i] * (1.0f - s.reverbMix * 0.35f) + wl[i]; R[i] = R[i] * (1.0f - s.reverbMix * 0.35f) + wr[i]; }
    }
}

const std::array<FxChain::Preset, 9>& FxChain::presets() {
    auto make = [](auto f) { FxSettings s; f(s); return s; };
    static const std::array<Preset, 9> list {{
        { "Limpo", "Sem efeitos: o som do timbre como ele é.", FxSettings {} },
        { "Sala de R&B", "Grave limpo, cola leve, delay curto e um hall quente.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 110; s.lowPass = 12000; s.compOn = true; s.threshold = -18; s.ratio = 2.5f; s.attackMs = 15; s.makeup = 2;
            s.stereoOn = true; s.width = 1.25f; s.chorus = 0.2f; s.delayOn = true; s.delayTime = 1; s.feedback = 0.3f; s.delayTone = 4500; s.delayMix = 0.12f;
            s.reverbOn = true; s.reverbType = 1; s.size = 0.45f; s.preDelayMs = 25; s.bright = 0.45f; s.reverbMix = 0.28f; }) },
        { "Lo-fi Fita", "Abafado e saturado, como uma fita velha.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 180; s.lowPass = 5200; s.resonance = 0.1f; s.satOn = true; s.satType = 0; s.drive = 0.45f; s.satTone = 0.3f; s.satMix = 0.8f;
            s.compOn = true; s.threshold = -20; s.ratio = 3; s.attackMs = 20; s.makeup = 3; s.reverbOn = true; s.reverbType = 0; s.size = 0.5f; s.bright = 0.25f; s.reverbMix = 0.22f; }) },
        { "Pad Gigante", "Largo, com chorus e um espaço enorme.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 140; s.lowPass = 14000; s.stereoOn = true; s.width = 1.7f; s.chorus = 0.45f; s.monoBass = 160;
            s.delayOn = true; s.delayTime = 1; s.pingPong = true; s.feedback = 0.45f; s.delayTone = 3500; s.delayMix = 0.2f;
            s.reverbOn = true; s.reverbType = 3; s.size = 0.7f; s.preDelayMs = 40; s.bright = 0.6f; s.reverbMix = 0.45f; }) },
        { "Club Wide", "Pra house e EDM: largo, comprimido e brilhante.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 160; s.lowPass = 18000; s.satOn = true; s.satType = 1; s.drive = 0.2f; s.satTone = 0.8f; s.satMix = 0.5f;
            s.compOn = true; s.threshold = -22; s.ratio = 4; s.attackMs = 5; s.makeup = 4; s.stereoOn = true; s.width = 1.6f; s.chorus = 0.15f; s.monoBass = 180;
            s.delayOn = true; s.delayTime = 2; s.pingPong = true; s.feedback = 0.3f; s.delayTone = 6000; s.delayMix = 0.14f;
            s.reverbOn = true; s.reverbType = 2; s.size = 0.4f; s.preDelayMs = 15; s.bright = 0.7f; s.reverbMix = 0.2f; }) },
        { "Dark Trap", "Escuro e pesado, com uma sala longa e fechada.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 90; s.lowPass = 3800; s.resonance = 0.2f; s.satOn = true; s.satType = 1; s.drive = 0.35f; s.satTone = 0.25f; s.satMix = 0.6f;
            s.delayOn = true; s.delayTime = 0; s.feedback = 0.4f; s.delayTone = 2500; s.delayMix = 0.16f;
            s.reverbOn = true; s.reverbType = 1; s.size = 0.8f; s.preDelayMs = 30; s.bright = 0.2f; s.reverbMix = 0.35f; }) },
        { "Vintage Keys", "Válvula quente e plate curto, como um Rhodes de estúdio.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 80; s.lowPass = 9000; s.satOn = true; s.satType = 1; s.drive = 0.3f; s.satTone = 0.5f; s.satMix = 0.7f;
            s.compOn = true; s.threshold = -16; s.ratio = 3; s.attackMs = 25; s.makeup = 2; s.stereoOn = true; s.width = 1.15f; s.chorus = 0.3f;
            s.reverbOn = true; s.reverbType = 2; s.size = 0.35f; s.preDelayMs = 10; s.bright = 0.5f; s.reverbMix = 0.22f; }) },
        { "Espaço", "Ecos ping-pong e uma cauda muito longa.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 200; s.lowPass = 11000; s.stereoOn = true; s.width = 1.5f; s.chorus = 0.3f;
            s.delayOn = true; s.delayTime = 1; s.pingPong = true; s.feedback = 0.6f; s.delayTone = 3000; s.delayMix = 0.3f;
            s.reverbOn = true; s.reverbType = 3; s.size = 0.95f; s.preDelayMs = 60; s.bright = 0.55f; s.reverbMix = 0.5f; }) },
        { "Quente", "Saturação de fita leve e cola, sem espaço.", make([](FxSettings& s) {
            s.filterOn = true; s.highPass = 60; s.lowPass = 10000; s.satOn = true; s.satType = 0; s.drive = 0.3f; s.satTone = 0.45f; s.satMix = 0.7f;
            s.compOn = true; s.threshold = -14; s.ratio = 2; s.attackMs = 30; s.makeup = 2; }) },
    }};
    return list;
}

const std::array<FxParam, 32>& fxParams() {
    using S = FxSettings;
    static const std::array<FxParam, 32> list {{
        { "fxFilterOn", "Filtro", 0, 1, 0, "", &S::filterOn },
        { "fxHighPass", "High pass", 20, 2000, 150, nullptr, &S::highPass },
        { "fxLowPass", "Low pass", 500, 20000, 4000, nullptr, &S::lowPass },
        { "fxResonance", "Ressonância", 0, 1, 0.5f, nullptr, &S::resonance },
        { "fxSatOn", "Saturação", 0, 1, 0, "", &S::satOn },
        { "fxSatType", "Tipo de saturação", 0, 2, 0, "FITA|VÁLVULA|BIT", &S::satType },
        { "fxDrive", "Drive", 0, 1, 0.5f, nullptr, &S::drive },
        { "fxSatTone", "Tom da saturação", 0, 1, 0.5f, nullptr, &S::satTone },
        { "fxSatMix", "Mix da saturação", 0, 1, 0.5f, nullptr, &S::satMix },
        { "fxCompOn", "Compressor", 0, 1, 0, "", &S::compOn },
        { "fxThreshold", "Threshold", -40, 0, -20, nullptr, &S::threshold },
        { "fxRatio", "Ratio", 1, 10, 3, nullptr, &S::ratio },
        { "fxAttack", "Attack", 1, 100, 15, nullptr, &S::attackMs },
        { "fxMakeup", "Ganho", 0, 12, 6, nullptr, &S::makeup },
        { "fxStereoOn", "Estéreo", 0, 1, 0, "", &S::stereoOn },
        { "fxWidth", "Largura", 0, 2, 1, nullptr, &S::width },
        { "fxChorus", "Chorus", 0, 1, 0.5f, nullptr, &S::chorus },
        { "fxMonoBass", "Grave mono", 20, 400, 120, nullptr, &S::monoBass },
        { "fxDelayOn", "Delay", 0, 1, 0, "", &S::delayOn },
        { "fxDelayTime", "Tempo do delay", 0, 3, 0, "1/4|1/8.|1/8|1/16", &S::delayTime },
        { "fxPingPong", "Ping-pong", 0, 1, 0, "", &S::pingPong },
        { "fxFeedback", "Feedback", 0, 0.9f, 0.45f, nullptr, &S::feedback },
        { "fxDelayTone", "Tom do delay", 800, 12000, 4000, nullptr, &S::delayTone },
        { "fxDelayMix", "Mix do delay", 0, 1, 0.5f, nullptr, &S::delayMix },
        { "fxReverbOn", "Reverb", 0, 1, 0, "", &S::reverbOn },
        { "fxReverbType", "Tipo de reverb", 0, 3, 0, "SALA|HALL|PLATE|ESPAÇO", &S::reverbType },
        { "fxSize", "Tamanho", 0, 1, 0.5f, nullptr, &S::size },
        { "fxPreDelay", "Pré-delay", 0, 100, 30, nullptr, &S::preDelayMs },
        { "fxBright", "Brilho", 0, 1, 0.5f, nullptr, &S::bright },
        { "fxReverbMix", "Mix do reverb", 0, 1, 0.5f, nullptr, &S::reverbMix },
        { "fxPreset", "Preset de FX", 0, 8, 0, "*", nullptr },
        { "master", "Master", -36, 6, -6, nullptr, nullptr },
    }};
    return list;
}
