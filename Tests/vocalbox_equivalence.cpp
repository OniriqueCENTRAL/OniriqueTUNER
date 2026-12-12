// Équivalence avec VOCALBOX : l'algorithme VOCALBOX d'ONIRIQUE TUNER, avec les réglages de VOCALBOX, doit sortir
// exactement ce que sortait le TUNER de VOCALBOX (références écrites par make_vocalbox_reference avec ses sources
// originales, commit 77b3bf4). Vérifie aussi que l'algorithme ONIRIQUE n'a pas bougé quand il passe par la bascule,
// et que les deux algorithmes ont la même latence.

#include "DSP/AlgorithmSwitch.h"
#include "vocalbox_cases.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace onirique::tune;

#ifndef VOCALBOX_REFERENCE_DIR
 #define VOCALBOX_REFERENCE_DIR "vocalbox_reference"
#endif

namespace
{
    int failures = 0;

    void check (bool ok, const char* what)
    {
        std::printf ("  %s  %s\n", ok ? "ok    " : "ÉCHEC ", what);
        if (! ok)
            ++failures;
    }

    /** Les réglages de VOCALBOX, exprimés avec ceux d'ONIRIQUE TUNER (Retune sous 0 -> Snap Ahead). */
    EngineParams tunerParams (const vbcases::CaseSettings& c)
    {
        EngineParams p;
        p.hq = c.hq;
        p.inputType = c.inputType;
        p.noteMask = c.noteMask;
        p.retuneMs = std::max (0.0f, c.retuneMs);
        p.snapAheadMs = std::max (0.0f, -c.retuneMs);
        p.hardTune = false;
        p.humanize = c.humanize;
        p.flex = c.flex;
        p.vibrato = c.vibrato;
        p.formant = false;
        p.mix = c.mix;
        return p;
    }

    /** Tailles de bloc : fixes (512), ou au hasard de 1 à 1024 (reproductible). */
    struct Blocks
    {
        bool random = false;
        std::uint32_t state = 12345;
        int next()
        {
            if (! random) return vbcases::blockSize;
            state = state * 1664525u + 1013904223u;
            return 1 + (int) ((state >> 8) % 1024u);
        }
    };

    template <typename Process>
    void run (std::vector<float>& left, std::vector<float>* right, Blocks blocks, Process&& process)
    {
        const int total = (int) left.size();
        for (int start = 0; start < total;)
        {
            const int n = std::min (blocks.next(), total - start);
            float* ch[2] = { left.data() + start, right != nullptr ? right->data() + start : nullptr };
            process (ch, right != nullptr ? 2 : 1, n);
            start += n;
        }
    }

    double maxDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        if (a.size() != b.size())
            return 1.0e9;
        double worst = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
            worst = std::max (worst, (double) std::abs (a[i] - b[i]));
        return worst;
    }

    double peak (const std::vector<float>& a)
    {
        double p = 0.0;
        for (float v : a) p = std::max (p, (double) std::abs (v));
        return p;
    }
}

int main()
{
    const std::string dir = VOCALBOX_REFERENCE_DIR;
    const auto voice = vbcases::readFloats (vbcases::path (dir, "voice_in"));
    if ((int) voice.size() != vbcases::numSamples)
    {
        std::printf ("Références introuvables dans %s (voir make_vocalbox_reference.cpp).\n", dir.c_str());
        return 1;
    }
    const auto sine = vbcases::detunedSine();

    // La sortie doit être la même, à l'arrondi près des calculs en virgule flottante d'un compilateur à l'autre
    // (ici, même compilateur : 0 attendu).
    constexpr double tolerance = 1.0e-5;

    std::printf ("Équivalence avec le TUNER de VOCALBOX (77b3bf4)\n");
    for (const auto& c : vbcases::cases())
    {
        const auto reference = vbcases::readFloats (vbcases::path (dir, c.name));
        const auto& input = c.voiceInput ? voice : sine;
        const EngineParams p = tunerParams (c);
        std::printf ("%s (pic de sortie %.3f)\n", c.name, peak (reference));

        char what[256];

        // 1. L'algorithme seul, derrière l'interface commune, en stéréo (deux canaux identiques, comme VOCALBOX).
        {
            VocalBoxAlgorithm algorithm;
            CorrectionAlgorithm& a = algorithm;
            a.setParams (p);
            a.prepare (vbcases::sampleRate);
            auto left = input, right = input;
            run (left, &right, {}, [&] (float** ch, int numCh, int n) { a.setParams (p); a.process (ch, numCh, n); });
            const double d = maxDifference (left, reference);
            std::snprintf (what, sizeof (what), "algorithme VOCALBOX, stéréo, blocs de 512 : écart max %.3g", d);
            check (d <= tolerance && maxDifference (left, right) == 0.0, what);
        }

        // 2. Des blocs de toutes les tailles, en mono : même sortie.
        {
            VocalBoxAlgorithm a;
            a.setParams (p);
            a.prepare (vbcases::sampleRate);
            auto left = input;
            run (left, nullptr, { true }, [&] (float** ch, int numCh, int n) { a.setParams (p); a.process (ch, numCh, n); });
            const double d = maxDifference (left, reference);
            std::snprintf (what, sizeof (what), "algorithme VOCALBOX, mono, blocs de 1 à 1024 : écart max %.3g", d);
            check (d <= tolerance, what);
        }

        // 3. Par la bascule du plugin, VOCALBOX choisi dès le départ.
        {
            AlgorithmSwitch s;
            s.setParams (p, (int) Algorithm::vocalbox);
            s.prepare (vbcases::sampleRate, vbcases::blockSize);
            auto left = input, right = input;
            run (left, &right, { true }, [&] (float** ch, int numCh, int n) { s.setParams (p, (int) Algorithm::vocalbox); s.process (ch, numCh, n); });
            const double d = maxDifference (left, reference);
            std::snprintf (what, sizeof (what), "bascule du plugin réglée sur VOCALBOX : écart max %.3g", d);
            check (d <= tolerance, what);
        }

        // 4. L'algorithme ONIRIQUE (par défaut) passe par la bascule sans changer d'un bit.
        {
            TuneEngine bare;
            bare.setParams (p);
            bare.prepare (vbcases::sampleRate);
            auto expected = input, expectedRight = input;
            run (expected, &expectedRight, { true }, [&] (float** ch, int numCh, int n) { bare.setParams (p); bare.process (ch, numCh, n); });

            AlgorithmSwitch s;
            s.setParams (p, (int) Algorithm::onirique);
            s.prepare (vbcases::sampleRate, vbcases::blockSize);
            auto left = input, right = input;
            run (left, &right, { true }, [&] (float** ch, int numCh, int n) { s.setParams (p, (int) Algorithm::onirique); s.process (ch, numCh, n); });
            check (maxDifference (left, expected) == 0.0 && maxDifference (right, expectedRight) == 0.0,
                   "algorithme ONIRIQUE par la bascule : identique au moteur d'ONIRIQUE TUNER");
        }
    }

    // La latence : la même pour les deux algorithmes, à toutes les fréquences et dans tous les modes.
    std::printf ("Latence\n");
    bool same = true;
    for (double fs : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (bool hq : { false, true })
            for (int type = 0; type < TuneEngine::numInputTypes; ++type)
                same = same && OniriqueAlgorithm::latencyFor (fs, hq, type) == VocalBoxAlgorithm::latencyFor (fs, hq, type)
                            && AlgorithmSwitch::latencyFor (fs, hq, type, 0) == AlgorithmSwitch::latencyFor (fs, hq, type, 1);
    check (same, "même latence pour ONIRIQUE et VOCALBOX (7 fréquences, LIVE / HQ, 5 registres)");

    std::printf (failures == 0 ? "\nTous les essais passent.\n" : "\n%d essai(s) en échec.\n", failures);
    return failures == 0 ? 0 : 1;
}
