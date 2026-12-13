#pragma once

#include "TuneEngine.h"
#include "vocalbox/TuneEngine.h"
#include "next/TuneEngine.h"

#include <array>

namespace onirique::tune
{

/** Les algorithmes de correction au choix (paramètre ALGORITHM). L'ordre est celui du paramètre enregistré dans les
    projets : en ajouter un se fait à la fin. */
enum class Algorithm
{
    onirique = 0,   // par défaut : le moteur du TUNER de VOCALBOX (77b3bf4), « NEW » en 1.4.0, qui remplace l’ancien moteur
    next = 1        // « NEW » : le même, avec des transitions de note en douceur et une voix moins figée (Source/DSP/next)
};

constexpr int numAlgorithms = 2;
constexpr const char* algorithmNames[numAlgorithms] = { "ONIRIQUE", "NEW" };

/** Ce que doit savoir faire un algorithme de correction pour prendre place dans le plugin : mêmes réglages
    (EngineParams), même traitement en place, mêmes notes pour le vocodeur et mêmes mesures pour l'affichage.

    Tout se passe dans le thread audio sauf prepare() (allocations) et popDisplayFrame() (interface). Pour ajouter un
    algorithme : une classe de plus ici, une entrée dans Algorithm et algorithmNames, et une place dans AlgorithmSwitch. */
class CorrectionAlgorithm
{
public:
    virtual ~CorrectionAlgorithm() = default;

    virtual void prepare (double sampleRate) = 0;
    virtual void reset() noexcept = 0;
    virtual void setParams (const EngineParams&) noexcept = 0;
    virtual int getLatencySamples() const noexcept = 0;
    virtual void process (float* const* channels, int numChannels, int numSamples) noexcept = 0;

    virtual const NoteEvent* getNoteEvents() const noexcept = 0;
    virtual int getNumNoteEvents() const noexcept = 0;

    virtual bool popDisplayFrame (DisplayFrame&) noexcept = 0;
};

//==============================================================================
/** Le TUNER de VOCALBOX (Source/DSP/vocalbox, copie exacte du commit 77b3bf4), branché comme le branchait VOCALBOX.

    Adaptations par rapport au module TUNER de VOCALBOX (Source/DSP/ModularChain.h, classe Tuner) :
    - les réglages viennent de ceux d'ONIRIQUE TUNER : LIVE / HQ, les cinq registres, HARD TUNE, FORMANT, notes
      retouchées ou ignorées, vibrato créé, vocodeur... que VOCALBOX fixait (toujours HQ, trois registres, ni HARD
      TUNE ni FORMANT). Avec les réglages de VOCALBOX, la sortie est celle de VOCALBOX (Tests/vocalbox_equivalence.cpp) ;
    - Sustain et Amount n'existent pas dans ce moteur : ils n'agissent pas ;
    - le Retune de VOCALBOX descend sous 0 (jusqu'à -3 ms : la note bascule sur la voix quelques ms plus loin, voir
      vocalbox/PitchCorrector.h) ; ONIRIQUE TUNER s'arrête à 0, d'où le réglage Snap Ahead : à Retune 0, Retune vaut
      -Snap Ahead pour ce moteur ;
    - comme dans VOCALBOX, une voix mono sur deux canaux (écart sous 1e-4) n'est accordée qu'une fois, puis recopiée. */
template <class Engine>
class ForkedAlgorithm final : public CorrectionAlgorithm
{
public:
    static constexpr float maxSnapAheadMs = 3.0f;

    static int latencyFor (double sampleRate, bool hq, int inputType) noexcept { return Engine::latencyFor (sampleRate, hq, inputType); }

    /** Les réglages d'ONIRIQUE TUNER traduits pour le moteur de VOCALBOX. */
    static vocalbox::EngineParams translate (const EngineParams&) noexcept;

    void prepare (double sampleRate) override;
    void reset() noexcept override;
    void setParams (const EngineParams& p) noexcept override { engine.setParams (translate (p)); }
    int getLatencySamples() const noexcept override { return engine.getLatencySamples(); }
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;

    const NoteEvent* getNoteEvents() const noexcept override { return noteEvents.data(); }
    int getNumNoteEvents() const noexcept override { return numNoteEvents; }

    bool popDisplayFrame (DisplayFrame&) noexcept override;

private:
    Engine engine;
    bool monoRun = false;
    std::array<NoteEvent, TuneEngine::maxNoteEvents> noteEvents {};
    int numNoteEvents = 0;
};

/** ONIRIQUE : le TUNER de VOCALBOX. NEW : sa suite (Source/DSP/next), mêmes réglages. */
using VocalBoxAlgorithm = ForkedAlgorithm<vocalbox::TuneEngine>;
using NextAlgorithm = ForkedAlgorithm<next::TuneEngine>;

} // namespace onirique::tune
