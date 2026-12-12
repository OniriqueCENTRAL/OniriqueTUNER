#include "AlgorithmSwitch.h"

#include <algorithm>
#include <cmath>

namespace onirique::tune
{

AlgorithmSwitch::AlgorithmSwitch()
    : algorithms { &onirique, &vocalbox }
{
}

int AlgorithmSwitch::clampAlgorithm (int algorithm) noexcept
{
    return std::clamp (algorithm, 0, numAlgorithms - 1);
}

int AlgorithmSwitch::latencyFor (double sampleRate, bool hq, int inputType, int algorithm) noexcept
{
    switch ((Algorithm) clampAlgorithm (algorithm))
    {
        case Algorithm::vocalbox: return VocalBoxAlgorithm::latencyFor (sampleRate, hq, inputType);
        case Algorithm::onirique: break;
    }
    return OniriqueAlgorithm::latencyFor (sampleRate, hq, inputType);
}

void AlgorithmSwitch::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate > 0.0 ? sampleRate : 44100.0;
    chunkSize = std::max (maxBlockSize, 256);
    for (auto& channel : scratch)
        channel.assign ((size_t) chunkSize, 0.0f);

    fadeLength = std::max (1, (int) std::lround (fadeSeconds * fs));
    follower = 1.0 - std::exp (-1.0 / (0.010 * fs));   // 10 ms

    // Les réglages d'abord : chaque moteur démarre directement dans le bon mode.
    for (auto* algorithm : algorithms)
    {
        algorithm->setParams (params);
        algorithm->prepare (fs);
    }

    active = incoming = wanted;
    phase = Phase::steady;
    shown.store (active, std::memory_order_release);
    for (auto& notes : held)
        notes.reset();
    numNoteEvents = 0;
}

void AlgorithmSwitch::reset() noexcept
{
    active = incoming = wanted;
    phase = Phase::steady;
    shown.store (active, std::memory_order_release);

    for (auto* algorithm : algorithms)
    {
        algorithm->setParams (params);
        algorithm->reset();
    }
    for (auto& notes : held)
        notes.reset();
    numNoteEvents = 0;
}

void AlgorithmSwitch::setParams (const EngineParams& p, int algorithm) noexcept
{
    params = p;
    wanted = clampAlgorithm (algorithm);

    algorithms[(size_t) active]->setParams (params);
    if (phase != Phase::steady)
        algorithms[(size_t) incoming]->setParams (params);
}

void AlgorithmSwitch::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numNoteEvents = 0;
    numChannels = std::min (numChannels, maxChannels);
    if (numChannels <= 0 || numSamples <= 0)
        return;

    // Le cas de tous les jours : un seul algorithme, appelé tel quel sur le bloc entier.
    if (phase == Phase::steady && wanted == active)
    {
        algorithms[(size_t) active]->process (channels, numChannels, numSamples);
        collectNotes (active, 0, true);
        return;
    }

    for (int offset = 0; offset < numSamples;)
    {
        const int length = std::min (chunkSize, numSamples - offset);
        processChunk (channels, numChannels, offset, length);
        offset += length;
    }
}

void AlgorithmSwitch::processChunk (float* const* channels, int numChannels, int offset, int numSamples) noexcept
{
    std::array<float*, maxChannels> part {};
    for (int c = 0; c < numChannels; ++c)
        part[(size_t) c] = channels[c] + offset;

    if (phase == Phase::steady && wanted != active)
        startWarming (wanted);
    else if (phase == Phase::warming && wanted != incoming)
    {
        if (wanted == active)
            phase = Phase::steady;   // retour au choix d'avant pendant le préchauffage : on n'a encore rien changé
        else
            startWarming (wanted);
    }
    // pendant le fondu, un nouveau choix attend sa fin

    if (phase == Phase::steady)
    {
        algorithms[(size_t) active]->process (part.data(), numChannels, numSamples);
        collectNotes (active, offset, true);
        return;
    }

    // Deux algorithmes : le nouveau reçoit la même voix, copiée avant que l'ancien ne la remplace par sa sortie.
    std::array<float*, maxChannels> copy {};
    for (int c = 0; c < numChannels; ++c)
    {
        copy[(size_t) c] = scratch[(size_t) c].data();
        std::copy (part[(size_t) c], part[(size_t) c] + numSamples, copy[(size_t) c]);
    }

    algorithms[(size_t) active]->process (part.data(), numChannels, numSamples);
    collectNotes (active, offset, true);
    algorithms[(size_t) incoming]->process (copy.data(), numChannels, numSamples);
    collectNotes (incoming, offset, false);

    if (phase == Phase::warming)
    {
        for (int i = 0; i < numSamples; ++i)
            follow (part[0][i], copy[0][i]);
        warmLeft -= numSamples;
        if (warmLeft <= 0)
        {
            phase = Phase::fading;
            fadePos = 0;
        }
        return;
    }

    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i < numSamples; ++i)
    {
        const int k = fadePos + i;
        const double after = k >= fadeLength ? 1.0 : 0.5 - 0.5 * std::cos (pi * ((double) k + 0.5) / (double) fadeLength);
        const double before = 1.0 - after;

        // Le niveau qu'aurait le mélange de deux sorties en phase, et celui qu'il a vraiment : la différence est compensée.
        follow (part[0][i], copy[0][i]);
        const double inPhase = before * std::sqrt (powerBefore) + after * std::sqrt (powerAfter);
        const double actual = before * before * powerBefore + after * after * powerAfter + 2.0 * before * after * powerCross;
        const double makeUp = actual > 1.0e-12 ? std::clamp (std::sqrt (inPhase * inPhase / actual), 1.0, 2.0) : 1.0;

        const auto gainBefore = (float) (makeUp * before), gainAfter = (float) (makeUp * after);
        for (int c = 0; c < numChannels; ++c)
        {
            float& out = part[(size_t) c][i];
            out = gainBefore * out + gainAfter * copy[(size_t) c][i];
        }
    }

    fadePos += numSamples;
    if (fadePos >= fadeLength)
        handOver (offset + numSamples - 1);
}

void AlgorithmSwitch::startWarming (int next) noexcept
{
    incoming = next;
    auto& algorithm = *algorithms[(size_t) incoming];
    algorithm.setParams (params);
    algorithm.reset();
    held[(size_t) incoming].reset();
    warmLeft = algorithm.getLatencySamples() + (int) std::lround (warmSeconds * fs);
    powerBefore = powerAfter = powerCross = 0.0;
    phase = Phase::warming;
}

void AlgorithmSwitch::handOver (int sampleOffset) noexcept
{
    const auto& before = held[(size_t) active];
    const auto& after = held[(size_t) incoming];
    for (int note = 0; note < 128; ++note)
    {
        if (before[(size_t) note] && ! after[(size_t) note])
            addNote (sampleOffset, note, 0, false);
        else if (after[(size_t) note] && ! before[(size_t) note])
            addNote (sampleOffset, note, 100, true);
    }

    active = incoming;
    phase = Phase::steady;
    shown.store (active, std::memory_order_release);
}

void AlgorithmSwitch::follow (float before, float after) noexcept
{
    powerBefore += follower * ((double) before * before - powerBefore);
    powerAfter += follower * ((double) after * after - powerAfter);
    powerCross += follower * ((double) before * after - powerCross);
}

void AlgorithmSwitch::collectNotes (int algorithm, int offset, bool forward) noexcept
{
    const auto& source = *algorithms[(size_t) algorithm];
    const auto* events = source.getNoteEvents();
    auto& notes = held[(size_t) algorithm];

    for (int i = 0; i < source.getNumNoteEvents(); ++i)
    {
        const auto& e = events[i];
        if (e.note >= 0 && e.note < 128)
            notes.set ((size_t) e.note, e.on);
        if (forward)
            addNote (offset + e.sampleOffset, e.note, e.velocity, e.on);
    }
}

void AlgorithmSwitch::addNote (int sampleOffset, int note, int velocity, bool on) noexcept
{
    if (numNoteEvents >= maxNoteEvents)
        return;

    auto& e = noteEvents[(size_t) numNoteEvents++];
    e.sampleOffset = sampleOffset;
    e.note = note;
    e.velocity = velocity;
    e.on = on;
}

bool AlgorithmSwitch::popDisplayFrame (DisplayFrame& frame) noexcept
{
    // Les mesures des autres algorithmes (celui qui préchauffe, celui qu'on vient de quitter) ne s'affichent pas.
    const int showing = shown.load (std::memory_order_acquire);
    DisplayFrame unused;
    for (int i = 0; i < numAlgorithms; ++i)
        if (i != showing)
            while (algorithms[(size_t) i]->popDisplayFrame (unused)) {}

    return algorithms[(size_t) showing]->popDisplayFrame (frame);
}

} // namespace onirique::tune
