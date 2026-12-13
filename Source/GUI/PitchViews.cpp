#include "PitchViews.h"
#include "Instrument.h"

#include "../DSP/Scales.h"

namespace onirique::ui
{

namespace
{
    juce::String noteName (int midi)
    {
        return tune::noteNames[((midi % 12) + 12) % 12];
    }

    int octaveOf (int midi)
    {
        return (int) std::floor ((double) midi / 12.0) - 1;
    }

    float easeOut (float x) noexcept
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
    }
}

//==============================================================================
PitchTrace::PitchTrace()
{
    sigil = juce::ImageCache::getFromMemory (BinaryData::sigil_png, BinaryData::sigil_pngSize);
    setInterceptsMouseClicks (false, false);
}

void PitchTrace::push (const tune::DisplayFrame& frame)
{
    in[(size_t) head] = frame.voiced ? frame.inMidi : 0.0f;
    out[(size_t) head] = frame.voiced ? frame.outMidi : 0.0f;
    head = (head + 1) % capacity;

    if (frame.voiced)
    {
        inNow = frame.inMidi;
        outNow = frame.outMidi;
        noteNow = frame.noteMidi;
        silentFor = 0.0;
    }
}

void PitchTrace::setNoteMask (std::uint16_t mask)
{
    noteMask = mask;
}

void PitchTrace::tick (double seconds)
{
    silentFor += seconds;
    noteAge += (float) seconds;

    const float target = silentFor < 0.18 ? 1.0f : 0.0f;
    const float rate = target > presence ? 14.0f : 2.2f;
    presence += juce::jlimit (0.0f, 1.0f, rate * (float) seconds) * (target - presence);

    // une nouvelle note entre en glissant de la droite
    const int note = juce::roundToInt (vocoderOn ? noteNow : outNow);
    if (presence > 0.5f && note != shownNote)
    {
        shownNote = note;
        noteAge = 0.0f;
    }

    // La fenêtre suit doucement la tessiture de ce qui est affiché : jamais
    // moins d'une octave, et toute la courbe reste visible.
    float lowest = 1000.0f, highest = 0.0f;
    int count = 0;
    for (int i = 0; i < capacity; ++i)
    {
        for (const float v : { in[(size_t) i], out[(size_t) i] })
        {
            if (v > 0.0f)
            {
                lowest = juce::jmin (lowest, v);
                highest = juce::jmax (highest, v);
                ++count;
            }
        }
    }

    if (count > 12)
    {
        float targetLow = lowest - 2.0f, targetHigh = highest + 2.0f;
        const float missing = 13.0f - (targetHigh - targetLow);
        if (missing > 0.0f)
        {
            targetLow -= 0.5f * missing;
            targetHigh += 0.5f * missing;
        }

        low += 0.12f * (targetLow - low);
        high += 0.12f * (targetHigh - high);
    }

    repaint();
}

void PitchTrace::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced (2.0f);
    glassBack (g, bounds, 8.0f);

    {
        juce::Graphics::ScopedSaveState clip (g);
        juce::Path glassShape;   // les coins arrondis du verre restent visibles sous le fondu
        glassShape.addRoundedRectangle (bounds.reduced (1.0f), 9.0f);
        g.reduceClipRegion (glassShape);

        const float labelWidth = 44.0f;
        const auto plot = bounds.withTrimmedLeft (labelWidth).reduced (0.0f, 14.0f);
        const float headX = plot.getRight() - 96.0f;   // l'instant présent ; à sa droite, ce qui vient
        const float lane = plot.getHeight() / (high - low);
        const auto yOf = [&] (float midi) { return plot.getBottom() - (midi - low) * lane; };
        const auto xOf = [&] (int i) { return plot.getX() + (headX - plot.getX()) * (float) i / (float) (capacity - 1); };
        const auto allowed = [this] (int note) { return (noteMask & (1u << (((note % 12) + 12) % 12))) != 0; };
        const int current = presence > 0.05f ? juce::roundToInt (vocoderOn ? noteNow : outNow) : -1000;

        // Les couloirs des notes : ceux de la gamme ressortent, celui de la note chantée s'allume
        for (int note = (int) std::ceil (low); note <= (int) std::floor (high); ++note)
        {
            const float y = yOf ((float) note);
            const auto band = juce::Rectangle<float> (bounds.getX(), y - 0.5f * lane, bounds.getWidth(), lane);
            if (note == current)
                g.setColour (pal::ember.withAlpha (0.10f * presence));
            else if (allowed (note))
                g.setColour (juce::Colours::white.withAlpha (note % 2 == 0 ? 0.022f : 0.012f));
            else
                continue;
            g.fillRect (band);
        }

        // Ce qui vient : une lueur au-delà de l'instant présent
        g.setGradientFill (juce::ColourGradient (pal::ember.withAlpha (0.09f), headX, 0.0f, pal::ember.withAlpha (0.0f), bounds.getRight(), 0.0f, false));
        g.fillRect (juce::Rectangle<float> (headX, bounds.getY(), bounds.getRight() - headX, bounds.getHeight()));
        g.setColour (pal::ember.withAlpha (0.22f));
        g.fillRect (juce::Rectangle<float> (headX - 0.5f, bounds.getY(), 1.0f, bounds.getHeight()));

        // Un bloc sous chaque note tenue
        {
            int start = -1, held = 0;
            for (int i = 0; i <= capacity; ++i)
            {
                const float v = i < capacity ? out[(size_t) ((head + i) % capacity)] : 0.0f;
                const int note = v > 0.0f ? juce::roundToInt (v) : 0;
                if (start >= 0 && note != held)
                {
                    if (i - start > 24)
                    {
                        const auto block = juce::Rectangle<float> (xOf (start), yOf ((float) held) - 0.36f * lane, xOf (i - 1) - xOf (start), 0.72f * lane);
                        g.setColour (pal::ember.withAlpha (0.10f));
                        g.fillRoundedRectangle (block, 4.0f);
                        g.setColour (pal::ember.withAlpha (0.32f));
                        g.drawRoundedRectangle (block, 4.0f, 1.0f);
                    }
                    start = -1;
                }
                if (start < 0 && note > 0)
                {
                    start = i;
                    held = note;
                }
            }
        }

        // Les deux courbes ; un trou dans la voix interrompt le trait
        const auto build = [&] (const std::array<float, capacity>& values)
        {
            juce::Path path;
            bool drawing = false;
            for (int i = 0; i < capacity; ++i)
            {
                const float v = values[(size_t) ((head + i) % capacity)];
                if (v <= 0.0f)
                {
                    drawing = false;
                    continue;
                }

                const float x = xOf (i);
                const float y = yOf (juce::jlimit (low - 1.0f, high + 1.0f, v));
                if (drawing)
                    path.lineTo (x, y);
                else
                    path.startNewSubPath (x, y);

                drawing = true;
            }
            return path;
        };

        const auto sung = build (in);
        const auto tuned = build (out);

        g.setColour (pal::haze.withAlpha (0.75f));
        g.strokePath (sung, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (pal::ember.withAlpha (0.16f));
        g.strokePath (tuned, juce::PathStrokeType (10.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (pal::ember.withAlpha (0.35f));
        g.strokePath (tuned, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (pal::emberHot);
        g.strokePath (tuned, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // La tête de la ligne, sur l'instant présent
        if (presence > 0.02f && out[(size_t) ((head + capacity - 1) % capacity)] > 0.0f)
        {
            const juce::Point<float> dot (headX, yOf (juce::jlimit (low - 1.0f, high + 1.0f, outNow)));
            g.setColour (pal::ember.withAlpha (0.3f * presence));
            g.fillEllipse (circle (dot, 12.0f));
            g.setColour (pal::bone.withAlpha (presence));
            g.fillEllipse (circle (dot, 5.5f));
        }

        // Le passé s'estompe vers la gauche
        juce::ColourGradient fade (pal::glass, plot.getX(), 0.0f, pal::glass.withAlpha (0.0f), plot.getX() + 220.0f, 0.0f, false);
        g.setGradientFill (fade);
        g.fillRect (juce::Rectangle<float> (bounds.getX(), bounds.getY(), labelWidth + 220.0f, bounds.getHeight()));

        // Les noms des notes de la gamme, par-dessus le fondu
        float lastLabelY = 1.0e6f;
        for (int note = (int) std::ceil (low); note <= (int) std::floor (high); ++note)
        {
            const float y = yOf ((float) note);
            if (! allowed (note) || lastLabelY - y < 11.0f)
                continue;
            lastLabelY = y;
            g.setColour (note == current ? pal::emberHot.withAlpha (0.6f + 0.4f * presence) : pal::rose.withAlpha (0.4f));
            g.setFont (fonts->monoFont (9.5f));
            g.drawText (noteName (note) + juce::String (octaveOf (note)), juce::Rectangle<float> (bounds.getX() + 12.0f, y - 6.0f, labelWidth - 12.0f, 12.0f),
                        juce::Justification::centredLeft, false);
        }

        // Au repos, le sigil en filigrane
        if (sigil.isValid() && presence < 0.98f)
        {
            const float h = plot.getHeight() * 0.72f, w = h * (float) sigil.getWidth() / (float) sigil.getHeight();
            g.setOpacity (0.16f * (1.0f - presence));
            g.drawImage (sigil, juce::Rectangle<float> (w, h).withCentre (plot.getCentre()), juce::RectanglePlacement::centred);
            g.setOpacity (1.0f);
        }

        // La note visée, en grand, en contour : elle entre en glissant de la droite à chaque changement
        if (shownNote > 0 && presence > 0.02f)
        {
            const float e = easeOut (noteAge / 0.32f);
            const auto label = noteName (shownNote) + juce::String (octaveOf (shownNote));
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (fonts->displayFont (64.0f, 0.02f), label, bounds.getX() + 66.0f + 34.0f * (1.0f - e), bounds.getY() + 78.0f);
            juce::Path outline;
            glyphs.createPath (outline);

            const float alpha = presence * e;
            g.setColour (pal::glass.withAlpha (0.55f * alpha));
            g.fillPath (outline);
            g.setColour (pal::ember.withAlpha (0.25f * alpha));
            g.strokePath (outline, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (pal::emberHot.withAlpha (alpha));
            g.strokePath (outline, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const int centsOff = juce::roundToInt ((inNow - (float) shownNote) * 100.0f);
            juce::String caption = (centsOff > 0 ? "+" : "") + juce::String (centsOff) + " cents";
            if (vocoderOn)
                caption << "   MIDI " << shownNote;
            g.setColour (pal::bone.withAlpha (0.85f * presence));
            g.setFont (fonts->monoFont (13.0f, 0.04f));
            g.drawText (caption, juce::Rectangle<float> (bounds.getX() + 68.0f, bounds.getY() + 90.0f, 220.0f, 18.0f), juce::Justification::centredLeft, false);
        }

        // Légende
        const float legendY = bounds.getBottom() - 15.0f;
        float x = bounds.getX() + 68.0f;
        g.setFont (fonts->monoFont (9.0f, 0.12f));
        const auto legend = [&] (juce::Colour mark, bool block, const juce::String& text, float width)
        {
            g.setColour (mark);
            if (block)
                g.fillRoundedRectangle (x, legendY - 4.0f, 8.0f, 8.0f, 2.0f);
            else
                g.fillRect (x, legendY - 0.75f, 14.0f, 1.5f);
            g.setColour (pal::rose.withAlpha (0.5f));
            g.drawText (text, juce::Rectangle<float> (x + 20.0f, legendY - 7.0f, width, 14.0f), juce::Justification::centredLeft, false);
            x += width + 28.0f;
        };
        legend (pal::haze, false, "VOIX", 32.0f);
        legend (pal::emberHot, false, "TUNER", 40.0f);
        legend (pal::ember.withAlpha (0.5f), true, "NOTE TENUE", 74.0f);
    }

    glassFront (g, bounds, 8.0f);
}

} // namespace onirique::ui
