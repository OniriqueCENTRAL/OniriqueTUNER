#include "CorrectionAlgorithms.h"

#include <algorithm>
#include <cmath>

namespace onirique::tune
{

static_assert (vocalbox::TuneEngine::maxNoteEvents <= TuneEngine::maxNoteEvents);
static_assert (vocalbox::TuneEngine::maxChannels == TuneEngine::maxChannels);

template <class Engine>
vocalbox::EngineParams ForkedAlgorithm<Engine>::translate (const EngineParams& p) noexcept
{
    vocalbox::EngineParams v;
    v.hq = p.hq;
    v.inputType = p.inputType;
    v.noteMask = p.noteMask;
    v.skipMask = p.skipMask;

    // Retune à 0 : l'accroche anticipée de VOCALBOX (Retune de 0 à -3 ms), réglée par Snap Ahead.
    const float snap = std::isfinite (p.snapAheadMs) ? std::clamp (p.snapAheadMs, 0.0f, maxSnapAheadMs) : 0.0f;
    v.retuneMs = p.retuneMs > 0.0f ? p.retuneMs : -snap;

    v.hardTune = p.hardTune;
    v.narrowVibrato = p.narrowVibrato;
    v.flex = p.flex;
    v.humanize = p.humanize;
    v.vibrato = p.vibrato;

    v.createdVibrato.on = p.createdVibrato.on;
    v.createdVibrato.shape = p.createdVibrato.shape;
    v.createdVibrato.rateHz = p.createdVibrato.rateHz;
    v.createdVibrato.depthCents = p.createdVibrato.depthCents;
    v.createdVibrato.delayMs = p.createdVibrato.delayMs;
    v.createdVibrato.onsetMs = p.createdVibrato.onsetMs;
    v.createdVibrato.variation = p.createdVibrato.variation;
    v.createdVibrato.amplitudeDb = p.createdVibrato.amplitudeDb;
    v.createdVibrato.timbreDb = p.createdVibrato.timbreDb;

    v.formant = p.formant;
    v.throat = p.throat;
    v.transpose = p.transpose;
    v.detuneCents = p.detuneCents;
    v.tracking = p.tracking;
    v.mix = p.mix;
    v.bypass = p.bypass;
    v.correct = true;      // la transposition pure (PITCHER) n'est pas un algorithme de correction
    v.monotone = false;

    v.vocoder = p.vocoder;
    v.vocoderVoicing = p.vocoderVoicing;
    v.vocoderBlend = p.vocoderBlend;
    v.harmonyMask = p.harmonyMask;
    return v;
}

template <class Engine>
void ForkedAlgorithm<Engine>::prepare (double sampleRate)
{
    engine.prepare (sampleRate);
    monoRun = false;
    numNoteEvents = 0;
}

template <class Engine>
void ForkedAlgorithm<Engine>::reset() noexcept
{
    engine.reset();
    monoRun = false;
    numNoteEvents = 0;
}

template <class Engine>
void ForkedAlgorithm<Engine>::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    // Comme le module TUNER de VOCALBOX : une voix mono sur deux canaux (ou presque, sous -80 dB d'écart) n'est accordée
    // qu'une fois puis recopiée ; si la stéréo revient, le canal droit reprend l'histoire du gauche.
    bool same = numChannels == 2;
    for (int i = 0; i < numSamples && same; ++i)
        same = std::abs (channels[0][i] - channels[1][i]) <= 1.0e-4f;

    if (! same && monoRun)
        engine.followFirstChannel();
    monoRun = same;

    engine.process (channels, same ? 1 : numChannels, numSamples);
    if (same)
        std::copy (channels[0], channels[0] + numSamples, channels[1]);

    // Les notes du vocodeur, dans le type commun (mêmes champs).
    numNoteEvents = engine.getNumNoteEvents();
    const auto* events = engine.getNoteEvents();
    for (int i = 0; i < numNoteEvents; ++i)
    {
        auto& e = noteEvents[(size_t) i];
        e.sampleOffset = events[i].sampleOffset;
        e.note = events[i].note;
        e.velocity = events[i].velocity;
        e.on = events[i].on;
    }
}

template <class Engine>
bool ForkedAlgorithm<Engine>::popDisplayFrame (DisplayFrame& frame) noexcept
{
    vocalbox::DisplayFrame f;
    if (! engine.popDisplayFrame (f))
        return false;

    frame.time = f.time;
    frame.inMidi = f.inMidi;
    frame.outMidi = f.outMidi;
    frame.noteMidi = f.noteMidi;
    frame.clarity = f.clarity;
    frame.level = f.level;
    frame.voiced = f.voiced;
    return true;
}

template class ForkedAlgorithm<vocalbox::TuneEngine>;
template class ForkedAlgorithm<next::TuneEngine>;

} // namespace onirique::tune
