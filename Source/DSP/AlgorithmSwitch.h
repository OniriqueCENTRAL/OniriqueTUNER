#pragma once

#include "CorrectionAlgorithms.h"

#include <array>
#include <atomic>
#include <bitset>
#include <vector>

namespace onirique::tune
{

/** Les algorithmes de correction et le passage de l'un à l'autre pendant la lecture.

    Un seul algorithme tourne d'habitude : la sortie est alors exactement la sienne, sans aucun calcul en plus. Quand
    on en choisit un autre :
    1. préchauffage : le nouveau repart de zéro et reçoit la même voix que l'ancien, dont on entend toujours la sortie,
       le temps de sa latence et de sa première mesure de hauteur (latence + 120 ms) ;
    2. fondu : 30 ms en cosinus de l'ancienne sortie vers la nouvelle. Les deux sont la même voix, accordée, à la même
       latence, mais les deux moteurs ne posent pas leurs grains au même endroit : leurs sorties ne sont pas en phase
       et un fondu linéaire creuserait le son (jusqu'à -5 dB mesurés). La corrélation des deux sorties est donc suivie
       en continu (sur ~10 ms, dès le préchauffage) et le fondu compensé pour garder le niveau (au plus +6 dB) ;
    3. le nouveau reste seul. Les notes que tenait le vocodeur de l'ancien et pas celui du nouveau s'éteignent en MIDI,
       celles du nouveau s'allument.
    Pendant les deux premières étapes (~250 ms en HQ), les deux algorithmes calculent : le double de CPU.

    Rien n'est alloué, verrouillé ni lu sur disque hors de prepare() : le choix arrive avec les réglages, dans le
    thread audio, et la bascule s'y fait entièrement. Seul `shown` (l'algorithme dont l'interface affiche les mesures)
    est partagé avec l'interface. */
class AlgorithmSwitch
{
public:
    static constexpr int maxChannels = TuneEngine::maxChannels;
    static constexpr int maxNoteEvents = 2 * TuneEngine::maxNoteEvents + 128;
    static constexpr double fadeSeconds = 0.030;
    static constexpr double warmSeconds = 0.120;

    AlgorithmSwitch();

    /** Hors du thread audio : alloue tout ce qui servira, pour des blocs jusqu'à maxBlockSize (au-delà, les blocs
        sont découpés pendant les bascules). */
    void prepare (double sampleRate, int maxBlockSize);
    void reset() noexcept;

    /** Les réglages, et l'algorithme voulu (voir Algorithm). Thread audio, à chaque bloc. */
    void setParams (const EngineParams&, int algorithm) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    int getLatencySamples() const noexcept { return algorithms[(size_t) active]->getLatencySamples(); }
    static int latencyFor (double sampleRate, bool hq, int inputType, int algorithm) noexcept;

    int getActiveAlgorithm() const noexcept { return active; }
    bool isSwitching() const noexcept { return phase != Phase::steady; }

    /** Notes produites pendant le dernier appel à process() (vocodeur actif). */
    const NoteEvent* getNoteEvents() const noexcept { return noteEvents.data(); }
    int getNumNoteEvents() const noexcept { return numNoteEvents; }

    /** Interface : dépile une mesure de l'algorithme qu'on entend, false s'il n'y en a plus. */
    bool popDisplayFrame (DisplayFrame&) noexcept;

private:
    enum class Phase { steady, warming, fading };

    static int clampAlgorithm (int) noexcept;
    void processChunk (float* const* channels, int numChannels, int offset, int numSamples) noexcept;
    void startWarming (int next) noexcept;
    void collectNotes (int algorithm, int offset, bool forward) noexcept;
    void addNote (int sampleOffset, int note, int velocity, bool on) noexcept;
    void handOver (int sampleOffset) noexcept;
    void follow (float before, float after) noexcept;

    VocalBoxAlgorithm vocalboxAlgorithm;
    NextAlgorithm nextAlgorithm;
    std::array<CorrectionAlgorithm*, numAlgorithms> algorithms;

    EngineParams params;
    double fs = 44100.0;
    int wanted = 0, active = 0, incoming = 0;
    Phase phase = Phase::steady;
    int warmLeft = 0, fadeLength = 1, fadePos = 0;
    double powerBefore = 0.0, powerAfter = 0.0, powerCross = 0.0, follower = 0.0;   // énergies lissées des deux sorties
    std::atomic<int> shown { 0 };

    int chunkSize = 0;
    std::array<std::vector<float>, maxChannels> scratch;

    std::array<NoteEvent, maxNoteEvents> noteEvents {};
    int numNoteEvents = 0;
    std::array<std::bitset<128>, numAlgorithms> held;   // notes que tient le vocodeur de chaque algorithme
};

} // namespace onirique::tune
