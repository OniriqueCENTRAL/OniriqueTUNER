#include "PluginEditor.h"

#include "GUI/Controls.h"
#include "GUI/Instrument.h"
#include "GUI/PitchViews.h"
#include "Parameters.h"
#include "GUI/OniriqueWindowSize.h"

namespace ids = onirique::params::id;
using namespace onirique::ui;

namespace
{
    /** Petit affichage de la latence déclarée. */
    class Chip final : public juce::Component
    {
    public:
        void setText (const juce::String& newText)
        {
            if (newText != text)
            {
                text = newText;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced (2.0f);
            glassBack (g, bounds, 4.0f);
            g.setColour (pal::rose.withAlpha (0.4f));
            g.setFont (fonts->monoFont (8.5f, 0.18f));
            g.drawText ("LATENCY", bounds.withTrimmedLeft (10.0f), juce::Justification::centredLeft, false);
            g.setColour (pal::ember.brighter (0.15f));
            g.setFont (fonts->monoBoldFont (12.0f, 0.02f));
            g.drawText (text, bounds.withTrimmedRight (10.0f), juce::Justification::centredRight, false);
            glassFront (g, bounds, 4.0f);
        }

    private:
        Fonts fonts;
        juce::String text;
    };

    /** VIBRATO, dans l'en-tête à côté de HARD TUNE : le témoin dit si le vibrato créé est en marche, le clic
        déroule son panneau de réglages. */
    class VibratoButton final : public juce::Button
    {
    public:
        explicit VibratoButton (std::atomic<float>* onValue) : juce::Button ("VIBRATO"), on (onValue)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip (juce::String::fromUTF8 ("Vibrato : ajoute un vibrato à la voix accordée, note par note, et règle ce qui compte "
                                                "pour du vibrato dans la voix. Clic pour ses réglages."));
        }

        void setCompact (bool shouldBeCompact) { if (shouldBeCompact != compact) { compact = shouldBeCompact; repaint(); } }
        void setOpen (bool isOpen) { if (isOpen != open) { open = isOpen; repaint(); } }
        void refresh() { const bool lit = on->load() > 0.5f; if (lit != shownLit) { shownLit = lit; repaint(); } }

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            const bool lit = on->load() > 0.5f;
            const auto key = getLocalBounds().toFloat().reduced (2.0f);
            keyCap (g, key, down || open, highlighted);

            const auto font = fonts->bodyFont (10.5f, 0.2f);
            const juce::String caption = compact ? "VIB" : "VIBRATO";
            const float textWidth = juce::GlyphArrangement::getStringWidth (font, caption);
            const float startX = key.getCentreX() - 0.5f * (6.0f + 9.0f + textWidth + 8.0f + 7.0f);

            led (g, { startX + 3.0f, key.getCentreY() }, lit ? 1.0f : 0.0f);
            g.setColour (lit || open ? pal::bone : (highlighted ? pal::ink : pal::inkDim));
            g.setFont (font);
            g.drawText (caption, juce::Rectangle<float> (startX + 15.0f, key.getY(), textWidth + 4.0f, key.getHeight()), juce::Justification::centredLeft, false);

            // petite flèche : vers le bas, vers le haut quand le panneau est ouvert
            const float cx = startX + 15.0f + textWidth + 8.0f + 3.5f, cy = key.getCentreY();
            const float d = open ? -1.0f : 1.0f;
            juce::Path arrow;
            arrow.startNewSubPath (cx - 3.5f, cy - 1.8f * d);
            arrow.lineTo (cx, cy + 1.8f * d);
            arrow.lineTo (cx + 3.5f, cy - 1.8f * d);
            g.setColour (pal::ink.withAlpha (0.6f));
            g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

    private:
        Fonts fonts;
        std::atomic<float>* on;
        bool compact = false, open = false, shownLit = false;
    };

    /** Le panneau déroulé par VIBRATO, comme celui d'Auto-Tune : le seuil qui distingue le vibrato de la voix de ses
        changements de note, puis le vibrato créé (en marche / arrêt, forme, vitesse, ampleur, délai, montée,
        variation d'un cycle à l'autre, et le volume et l'éclat qui le suivent). */
    class VibratoPanel final : public juce::Component
    {
    public:
        explicit VibratoPanel (juce::AudioProcessorValueTreeState& state)
            : power (*state.getParameter (ids::vibOn), "ON", "OFF"),
              shape (*state.getParameter (ids::vibShape), { "SINE", "TRIANGLE", "SQUARE", "SAW" }),
              threshold (*state.getParameter (ids::vibThreshold), { "WIDE", "NARROW" }),
              rate (state, ids::vibRate, "Rate"),
              depth (state, ids::vibDepth, "Depth"),
              delay (state, ids::vibDelay, "Delay"),
              onset (state, ids::vibOnset, "Onset"),
              variation (state, ids::vibVariation, "Variation"),
              amplitude (state, ids::vibAmplitude, "Amplitude"),
              timbre (state, ids::vibTimbre, "Timbre")
        {
            for (auto* child : std::initializer_list<juce::Component*> { &power, &shape, &threshold, &rate, &depth, &delay, &onset, &variation, &amplitude, &timbre })
                addAndMakeVisible (child);
            threshold.setTooltip (juce::String::fromUTF8 ("Seuil de vibrato. WIDE : les vibratos amples de la voix sont gardés. NARROW : pour un "
                                                          "vibrato discret ; les glissés et les attaques par en dessous gardent leur forme."));
            brushed = brushedMetal();
            setSize (580, 262);
        }

        void paint (juce::Graphics& g) override
        {
            // une plaque de métal posée par-dessus la façade, avec son ombre
            const auto plate = getLocalBounds().toFloat().reduced (8.0f);
            juce::Path outline;
            outline.addRoundedRectangle (plate, 6.0f);
            juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 18, { 0, 8 }).drawForPath (g, outline);
            {
                juce::Graphics::ScopedSaveState save (g);
                g.reduceClipRegion (outline);
                drawFaceplate (g, plate, brushed);
            }
            g.setColour (juce::Colours::black);
            g.strokePath (outline, juce::PathStrokeType (1.0f));
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawLine (plate.getX() + 6.0f, plate.getY() + 1.0f, plate.getRight() - 6.0f, plate.getY() + 1.0f, 1.0f);

            sectionTitle (g, "VIBRATO", plate.getX() + 16.0f, plate.getY() + 22.0f, plate.getRight() - 104.0f);
            g.setColour (pal::inkDim);
            g.setFont (fonts->monoFont (9.0f, 0.06f));
            g.drawText ("ADDED TO THE TUNED VOICE, NOTE BY NOTE", juce::Rectangle<float> (plate.getX() + 16.0f, plate.getY() + 32.0f, 300.0f, 14.0f),
                        juce::Justification::centredLeft, false);
            ink (g, "SHAPE", { plate.getX() + 16.0f, plate.getY() + 52.0f, 200.0f, 14.0f }, juce::Justification::centredLeft, 9.5f, 0.55f);
            ink (g, "VOICE VIBRATO", { (float) threshold.getX() + 2.0f, plate.getY() + 52.0f, 200.0f, 14.0f }, juce::Justification::centredLeft, 9.5f, 0.55f);
            groove (g, (float) threshold.getX() - 12.0f, plate.getY() + 54.0f, (float) threshold.getX() - 12.0f, plate.getY() + 102.0f);
        }

        void resized() override
        {
            const auto plate = getLocalBounds().reduced (8);
            power.setBounds (plate.getRight() - 16 - 76, plate.getY() + 10, 76, 30);
            shape.setBounds (plate.getX() + 14, plate.getY() + 68, 352, 30);
            threshold.setBounds (plate.getRight() - 14 - 168, plate.getY() + 68, 168, 30);

            const int top = plate.getY() + 110, width = (plate.getWidth() - 24) / 7;
            int x = plate.getX() + 12;
            for (auto* knob : { &rate, &depth, &delay, &onset, &variation, &amplitude, &timbre })
            {
                knob->setBounds (x, top, width, plate.getBottom() - top - 8);
                x += width;
            }
        }

    private:
        Fonts fonts;
        juce::Image brushed;
        LedButton power;
        ChoiceSwitch shape, threshold;
        Knob rate, depth, delay, onset, variation, amplitude, timbre;
    };

    /** Couvre l'interface quand le panneau VIBRATO est ouvert : un clic à côté le referme. */
    class ClickCatcher final : public juce::Component
    {
    public:
        std::function<void()> onClick;
        void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    };
}

//==============================================================================
class OniriqueTunerEditor::Content final : public juce::Component
{
public:
    explicit Content (OniriqueTunerProcessor& p)
        : tuner (p),
          modeSwitch (*p.apvts.getParameter (ids::mode), { "LIVE", "HQ" }),
          algorithmSwitch (*p.apvts.getParameter (ids::algorithm), { onirique::tune::algorithmNames[0], onirique::tune::algorithmNames[1] }),
          power (*p.apvts.getParameter (ids::bypass), "ON", "OFF", true),
          hardTuneButton (*p.apvts.getParameter (ids::hardTune), "HARD TUNE", "HARD TUNE"),
          notes (p.apvts, [&p] { return p.getNoteMask(); }),
          formantButton (*p.apvts.getParameter (ids::formant), "FORMANT", "FORMANT"),
          throat (p.apvts, ids::throat, "Throat"),
          transpose (p.apvts, ids::transpose, "Transpose", true),
          detune (p.apvts, ids::detune, "Detune", true),
          vocoderButton (*p.apvts.getParameter (ids::vocoder), "VOCODER", "VOCODER"),
          blend (p.apvts, ids::blend, "Blend"),
          tracking (p.apvts, ids::tracking, "Tracking"),
          retune (p.apvts, ids::retune, "Retune Speed"),
          flex (p.apvts, ids::flex, "Flex-Tune"),
          sustain (p.apvts, ids::sustain, "Sustain", true),
          amount (p.apvts, ids::amount, "Amount"),
          vibrato (p.apvts, ids::vibrato, "Natural Vibrato", true),
          mix (p.apvts, ids::mix, "Mix"),
          snapAhead (p.apvts, ids::snapAhead, "Snap Ahead"),
          vibratoButton (p.apvts.getRawParameterValue (ids::vibOn)),
          vibratoPanel (p.apvts)
    {
        sigil = juce::ImageCache::getFromMemory (BinaryData::sigil_png, BinaryData::sigil_pngSize);
        brushed = brushedMetal();

        const auto fill = [&p] (juce::ComboBox& box, const char* parameterId)
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter (parameterId)))
                box.addItemList (choice->choices, 1);
        };

        fill (inputBox, ids::input);
        fill (keyBox, ids::key);
        fill (scaleBox, ids::scale);
        fill (voicingBox, ids::voicing);
        inputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, ids::input, inputBox);
        keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, ids::key, keyBox);
        scaleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, ids::scale, scaleBox);
        voicingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, ids::voicing, voicingBox);

        for (auto* child : std::initializer_list<juce::Component*> { &dial, &trace, &modeSwitch, &latency, &power, &hardTuneButton, &inputBox, &keyBox, &scaleBox,
                                                                      &notes, &formantButton, &throat, &transpose, &detune, &vocoderButton,
                                                                      &voicingBox, &blend, &tracking, &retune, &flex, &sustain, &vibrato, &amount, &mix,
                                                                      &algorithmSwitch })
            addAndMakeVisible (child);
        addChildComponent (snapAhead);   // à la place d'Amount, avec l'algorithme VOCALBOX

        algorithmSwitch.setTooltip (juce::String::fromUTF8 ("Algorithme de correction. ONIRIQUE : celui d'ONIRIQUE TUNER. NEW : celui du TUNER de "
                                                            "VOCALBOX, plus proche d'Auto-Tune Pro à Retune 0 (Sustain et Amount n'y agissent pas ; "
                                                            "SNAP AHEAD, à Retune 0, fait basculer la note sur la voix jusqu'à 3 ms plus tôt). "
                                                            "Changer pendant la lecture se fait en fondu, sans clic."));
        power.setVisible (false);   // marche / arrêt : IN dans la barre « Nuit »

        addAndMakeVisible (vibratoButton);
        addChildComponent (catcher);
        addChildComponent (vibratoPanel);
        vibratoButton.onClick = [this] { showVibrato (! vibratoPanel.isVisible()); };
        catcher.onClick = [this] { showVibrato (false); };

        // Fin du nom ONIRIQUE Tuner dans l'en-tête : les touches ne vont pas plus à gauche.
        brandRight = brandX + juce::GlyphArrangement::getStringWidth (fonts->displayFont (15.0f, 0.14f), "ONIRIQUE") + 10.0f
                   + juce::GlyphArrangement::getStringWidth (fonts->dreamFont (33.0f), "Tuner");

        formant = p.apvts.getRawParameterValue (ids::formant);
        setSize (baseWidth, baseHeight);
        layout();
        refresh (0.0);
    }

    void refresh (double seconds)
    {
        onirique::tune::DisplayFrame frame;
        while (tuner.popDisplayFrame (frame))
        {
            dial.push (frame);
            trace.push (frame);
        }

        dial.tick (seconds);
        trace.setNoteMask (tuner.getNoteMask());
        trace.tick();
        notes.refresh();

        const double ms = tuner.getLatencyMs();
        latency.setText (ms < 0.05 ? "0 ms" : juce::String (ms, 1) + " ms");

        // La longueur de gorge n'agit qu'avec les formants préservés.
        const bool preserve = formant->load() > 0.5f;
        if (preserve != throat.isEnabled())
        {
            throat.setEnabled (preserve);
            throat.setAlpha (preserve ? 1.0f : 0.4f);
        }

        vibratoButton.refresh();

        // Hard Tune impose la note, plate, et saute d'une note à l'autre d'un
        // coup : Retune Speed, Flex-Tune, Sustain et Natural Vibrato n'ont plus
        // rien à régler (le vibrato créé, lui, s'ajoute toujours).
        const bool natural = ! tuner.isHardTuneOn();
        if (natural != flex.isEnabled())
        {
            for (auto* knob : { &retune, &flex, &vibrato })
            {
                knob->setEnabled (natural);
                knob->setAlpha (natural ? 1.0f : 0.4f);
            }
        }

        // Algorithme VOCALBOX : Sustain et Amount n'existent pas dans ce moteur ; SNAP AHEAD prend la place d'Amount et
        // n'agit qu'à Retune 0.
        const bool vocalbox = tuner.getAlgorithm() == (int) onirique::tune::Algorithm::vocalbox;
        const auto setLive = [] (Knob& knob, bool live)
        {
            if (live != knob.isEnabled())
            {
                knob.setEnabled (live);
                knob.setAlpha (live ? 1.0f : 0.4f);
            }
        };
        setLive (sustain, natural && ! vocalbox);
        setLive (snapAhead, natural && tuner.isRetuneAtZero());
        if (vocalbox != snapAhead.isVisible())
        {
            snapAhead.setVisible (vocalbox);
            amount.setVisible (! vocalbox);
        }

        // Les réglages du vocodeur s'éclairent quand il est en marche.
        const bool vocoding = tuner.isVocoderOn();
        dial.setVocoder (vocoding);
        dial.setFlex (natural ? tuner.getFlex() : 0.0f);
        if (vocoding != blend.isEnabled())
        {
            blend.setEnabled (vocoding);
            voicingBox.setEnabled (vocoding);
            blend.setAlpha (vocoding ? 1.0f : 0.45f);
            voicingBox.setAlpha (vocoding ? 1.0f : 0.45f);
        }
    }

    void paint (juce::Graphics& g) override
    {
        // La façade ne change jamais : on la dessine une fois, à la résolution
        // réelle de l'écran, et on la recolle ensuite.
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        if (background.isNull() || std::abs (scale - backgroundScale) > 0.01f)
        {
            backgroundScale = scale;
            background = juce::Image (juce::Image::RGB, juce::roundToInt ((float) baseWidth * scale), juce::roundToInt ((float) baseHeight * scale), false);
            juce::Graphics bg (background);
            bg.addTransform (juce::AffineTransform::scale (scale));
            drawBackground (bg);
        }

        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (background, getLocalBounds().toFloat());
    }

    /** HARD TUNE puis VIBRATO se rangent dans l'en-tête, à gauche de la pastille
        de licence dont la largeur suit son texte ; VIBRATO se raccourcit s'il
        manque de place devant le nom. */
    void placeHardTune (int right)
    {
        hardTuneButton.setBounds (right - 116, 17, 116, 32);

        int width = 112;
        int x = right - 116 - 8 - width;
        const bool compact = (float) x < std::max (brandRight, (float) algorithmSwitch.getRight()) + 12.0f;
        if (compact)
        {
            width = 80;
            x = right - 116 - 8 - width;
        }
        vibratoButton.setCompact (compact);
        vibratoButton.setBounds (x, 17, width, 32);
        if (vibratoPanel.isVisible())
            placeVibratoPanel();
    }

private:
    static constexpr float brandX = 58.0f;

    void showVibrato (bool show)
    {
        catcher.setBounds (getLocalBounds());
        catcher.setVisible (show);
        vibratoPanel.setVisible (show);
        vibratoButton.setOpen (show);
        if (show)
        {
            placeVibratoPanel();
            catcher.toFront (false);
            vibratoPanel.toFront (false);
        }
    }

    void placeVibratoPanel()
    {
        const int x = juce::jlimit (4, baseWidth - 4 - vibratoPanel.getWidth(), vibratoButton.getX() - 8);
        vibratoPanel.setTopLeftPosition (x, vibratoButton.getBottom() - 2);
    }

    void layout()
    {
        // En-tête
        power.setBounds (868, 17, 72, 32);   // la place du bouton ⋯ (couleur de l'interface) à droite
        latency.setBounds (738, 17, 122, 32);
        modeSwitch.setBounds (590, 17, 140, 32);
        algorithmSwitch.setBounds (34, 17, 236, 32);   // au-dessus de la colonne SOURCE

        // SOURCE
        inputBox.setBounds (34, 110, 236, 32);
        keyBox.setBounds (34, 180, 84, 32);
        scaleBox.setBounds (126, 180, 144, 32);
        notes.setBounds (34, 250, 236, 84);

        // Centre
        dial.setBounds (362, 72, 276, 276);

        // TIMBRE
        formantButton.setBounds (730, 106, 236, 32);
        throat.setBounds (728, 146, 78, 98);
        transpose.setBounds (809, 146, 78, 98);
        detune.setBounds (890, 146, 78, 98);

        // VOCODER
        vocoderButton.setBounds (730, 268, 120, 32);
        voicingBox.setBounds (858, 268, 108, 32);
        blend.setBounds (732, 310, 234, 26);

        trace.setBounds (18, 356, 964, 112);

        // Rangée du bas
        tracking.setBounds (24, 500, 104, 120);
        retune.setBounds (140, 482, 150, 156);
        flex.setBounds (294, 482, 150, 156);
        sustain.setBounds (448, 482, 150, 156);
        vibrato.setBounds (602, 482, 150, 156);
        amount.setBounds (764, 500, 104, 120);
        snapAhead.setBounds (764, 500, 104, 120);
        mix.setBounds (874, 500, 104, 120);
    }

    void drawBackground (juce::Graphics& g) const
    {
        const auto bounds = juce::Rectangle<float> ((float) baseWidth, (float) baseHeight);
        drawFaceplate (g, bounds, brushed);

        // la marque est dans la barre « Nuit » au-dessus

        groove (g, 0.0f, 64.0f, bounds.getRight(), 64.0f);

        // SOURCE, à gauche
        sectionTitle (g, "INPUT TYPE", 34.0f, 92.0f, 270.0f);
        sectionTitle (g, "KEY", 34.0f, 164.0f, 118.0f);
        sectionTitle (g, "SCALE", 126.0f, 164.0f, 270.0f);
        sectionTitle (g, "NOTES", 34.0f, 234.0f, 270.0f);
        groove (g, 300.0f, 76.0f, 300.0f, 340.0f);

        // TIMBRE et VOCODER, à droite
        groove (g, 700.0f, 76.0f, 700.0f, 340.0f);
        sectionTitle (g, "TIMBRE", 730.0f, 92.0f, 966.0f);
        sectionTitle (g, "VOCODER", 730.0f, 254.0f, 966.0f);

        groove (g, 18.0f, 476.0f, 982.0f, 476.0f);
    }

    OniriqueTunerProcessor& tuner;
    Fonts fonts;
    public:
    void dropBackground() { background = {}; }
    private:
    juce::Image sigil, brushed, background;
    float backgroundScale = 0.0f;
    std::atomic<float>* formant = nullptr;

    TunerDial dial;
    PitchTrace trace;
    ChoiceSwitch modeSwitch, algorithmSwitch;
    Chip latency;
    LedButton power, hardTuneButton;
    juce::ComboBox inputBox, keyBox, scaleBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> inputAttachment, keyAttachment, scaleAttachment;
    NoteGrid notes;
    LedButton formantButton;
    Knob throat, transpose, detune;
    LedButton vocoderButton;
    juce::ComboBox voicingBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> voicingAttachment;
    Fader blend;
    Knob tracking, retune, flex, sustain, vibrato, amount, mix, snapAhead;
    VibratoButton vibratoButton;
    ClickCatcher catcher;
    VibratoPanel vibratoPanel;
    float brandRight = 300.0f;
};

//==============================================================================
OniriqueTunerEditor::OniriqueTunerEditor (OniriqueTunerProcessor& p)
    : AudioProcessorEditor (&p),
      tuner (p)
{
    setLookAndFeel (&lookAndFeel);

    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);

    addAndMakeVisible (bar);
    bar.onThemeChanged = [this] { themeSeen = -1; };

   #if ! ONIRIQUE_TEST_BUILD   // la version d'essai locale n'a pas de licence
    licenseOverlay = std::make_unique<onirique::license::Overlay> ("ONIRIQUE TUNER", p.license);
    addAndMakeVisible (*licenseOverlay);
   #endif

    // taille d'ouverture : la règle commune des plugins ONIRIQUE (GUI/OniriqueWindowSize.h)
    constexpr int fullHeight = baseHeight + kTop;   // la façade et la barre au-dessus
    const int w = onirique::window::openingSize (p.apvts.state, "ONIRIQUE TUNER", { baseWidth, fullHeight },
                                                 { baseWidth * 7 / 10, fullHeight * 7 / 10 }, { baseWidth * 2, fullHeight * 2 }).x;
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / (double) fullHeight);
    setResizeLimits (baseWidth * 7 / 10, fullHeight * 7 / 10, baseWidth * 2, fullHeight * 2);
    setSize (w, juce::roundToInt ((float) w * fullHeight / baseWidth));
    sizeRestored = true;

    startTimerHz (30);
}

OniriqueTunerEditor::~OniriqueTunerEditor()
{
    stopTimer();
    onirique::window::rememberOnThisComputer ("ONIRIQUE TUNER", getWidth(), getHeight());
    licenseOverlay.reset();
    content.reset();
    setLookAndFeel (nullptr);
}

void OniriqueTunerEditor::paint (juce::Graphics& g)
{
    g.fillAll (pal::plateBottom);
}

juce::Image OniriqueTunerEditor::barSigil()
{
    return juce::ImageCache::getFromMemory (BinaryData::sigil_png, BinaryData::sigil_pngSize);
}

void OniriqueTunerEditor::resized()
{
    if (content == nullptr)
        return;

    const float scale = (float) getWidth() / (float) baseWidth;
    content->setTransform (juce::AffineTransform::scale (scale));
    content->setBounds (0, kTop, baseWidth, baseHeight);   // sous la barre « Nuit »

    bar.setPillWidth (licenseOverlay != nullptr ? licenseOverlay->pillWidth() : 0);
    bar.place (scale, getLocalBounds());
    if (licenseOverlay != nullptr)
        licenseOverlay->fit (getLocalBounds(), scale, bar.getPillArea(), juce::Justification::centredRight);
    content->placeHardTune (580);
    tuner.setEditorScale (scale);
    if (sizeRestored) onirique::window::remember (tuner.apvts.state, getWidth(), getHeight());   // taille gardée avec le projet
}

void OniriqueTunerEditor::timerCallback()
{
    // la couleur de l'interface (menu ⋯, ou changée dans un autre plugin ONIRIQUE) : tout se redessine
    if (onirique::look::changedSince (themeSeen))
    {
        lookAndFeel.applyColours();
        sendLookAndFeelChange();   // les menus (INPUT TYPE, KEY, SCALE) reprennent leurs couleurs tout de suite
        if (content != nullptr) content->dropBackground();   // le fond en cache se recalcule dans la nouvelle teinte
        std::function<void (juce::Component&)> all = [&all] (juce::Component& k) { k.repaint(); for (auto* ch : k.getChildren()) all (*ch); };
        all (*this);
    }
    refreshDisplays (1.0 / 30.0);
}

void OniriqueTunerEditor::refreshDisplays (double seconds)
{
    if (content != nullptr)
        content->refresh (seconds);
}
