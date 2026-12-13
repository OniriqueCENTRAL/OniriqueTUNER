#pragma once

#include "../DSP/TuneEngine.h"
#include "Theme.h"

namespace onirique::ui
{

//==============================================================================
/** La ligne de voix, au cœur de l'interface : la hauteur chantée et la hauteur corrigée défilent de droite à
    gauche sur les lignes des notes de la gamme, un bloc sous chaque note tenue, la note visée en grand.
    Au repos, le sigil en filigrane. */
class PitchTrace final : public juce::Component
{
public:
    PitchTrace();

    void push (const tune::DisplayFrame&);
    void setNoteMask (std::uint16_t mask);
    void tick (double seconds);

    /** Vocodeur en marche : la note affichée est la note MIDI tirée de la voix. */
    void setVocoder (bool isOn) noexcept { vocoderOn = isOn; }

    void paint (juce::Graphics&) override;

private:
    static constexpr int capacity = 1536;      // un peu plus de 4 secondes

    Fonts fonts;
    juce::Image sigil;
    std::array<float, capacity> in {}, out {};  // 0 = pas de voix
    int head = 0;
    float low = 53.5f, high = 66.5f;            // notes visibles en bas et en haut
    std::uint16_t noteMask = 0x0fff;

    bool vocoderOn = false;
    float inNow = 60.0f, outNow = 60.0f, noteNow = 60.0f;
    float presence = 0.0f;
    double silentFor = 10.0;
    int shownNote = -1;
    float noteAge = 1.0f;                       // secondes depuis le dernier changement de note (son entrée animée)
};

} // namespace onirique::ui
