// NEW face à ONIRIQUE (le TUNER de VOCALBOX) sur une même mélodie chantée (synthétique) : les changements de note
// ne doivent plus sauter d'un coup, les notes tenues rester justes, et le son garder son niveau.
//   next_test            les mesures et les vérifications

#include "DSP/CorrectionAlgorithms.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace onirique::tune;

namespace
{
constexpr double fs = 44100.0;
constexpr double pi = 3.14159265358979323846;

/** Une phrase chantée : notes un peu fausses, vibrato, glissés courts entre les notes, harmoniques et souffle. */
std::vector<float> melody()
{
    struct Note { double midi, seconds; };
    const Note notes[] = { { 48.3, 0.35 }, { 50.8, 0.30 }, { 52.2, 0.40 }, { 47.7, 0.30 }, { 53.1, 0.45 }, { 50.1, 0.40 } };
    std::vector<double> pitch;
    for (size_t i = 0; i < std::size (notes); ++i)
        for (int n = 0; n < (int) (notes[i].seconds * fs); ++n)
        {
            const double t = n / fs;
            double m = notes[i].midi + 0.15 * std::sin (2.0 * pi * 5.3 * t) * std::min (1.0, t / 0.2);
            if (i > 0 && t < 0.04)   // arrive en glissant depuis la note d'avant
                m += (notes[i - 1].midi - notes[i].midi) * 0.5 * (1.0 + std::cos (pi * t / 0.04));
            pitch.push_back (m);
        }

    std::vector<float> out (pitch.size());
    double phase = 0.0;
    unsigned seed = 1;
    for (size_t n = 0; n < out.size(); ++n)
    {
        phase += 440.0 * std::pow (2.0, (pitch[n] - 69.0) / 12.0) / fs;
        phase -= std::floor (phase);
        double s = 0.0;
        for (int h = 1; h <= 10; ++h)
            s += std::sin (2.0 * pi * h * phase) / (h * (1.0 + 0.3 * h));
        seed = seed * 1664525u + 1013904223u;
        const double noise = ((seed >> 9) / 4194304.0 - 1.0) * 0.004;
        const double t = (double) n / fs, end = (double) out.size() / fs;
        const double env = std::clamp ((t - 0.03) / 0.02, 0.0, 1.0) * std::clamp ((end - 0.03 - t) / 0.02, 0.0, 1.0);
        out[n] = (float) (0.3 * s * env + noise);
    }
    return out;
}

struct Result
{
    double biggestJump = 0.0;    // plus grand saut de la correction d'une mesure à la suivante (demi-tons) : la marche ajoutée à la voix
    double offCents = 0.0;       // écart médian à la note sur les parties tenues (cents)
    double rms = 0.0;
};

Result run (CorrectionAlgorithm& algorithm, const std::vector<float>& input, float retuneMs)
{
    EngineParams p;
    p.hq = true;
    p.inputType = 2;
    p.retuneMs = retuneMs;
    p.noteMask = 0x0fff;
    algorithm.setParams (p);
    algorithm.prepare (fs);

    std::vector<float> left = input, right = input;
    std::vector<DisplayFrame> frames;
    for (size_t at = 0; at < left.size(); at += 512)
    {
        const int n = (int) std::min<size_t> (512, left.size() - at);
        float* ch[] = { left.data() + at, right.data() + at };
        algorithm.setParams (p);
        algorithm.process (ch, 2, n);
        for (DisplayFrame f; algorithm.popDisplayFrame (f);)
            frames.push_back (f);
    }

    Result r;
    std::vector<double> off;
    for (size_t i = 1; i < frames.size(); ++i)
    {
        const auto &a = frames[i - 1], &b = frames[i];
        if (! a.voiced || ! b.voiced)
            continue;
        r.biggestJump = std::max (r.biggestJump, (double) std::abs ((b.outMidi - b.inMidi) - (a.outMidi - a.inMidi)));
        if (std::abs (b.inMidi - a.inMidi) < 0.02 && b.noteMidi == a.noteMidi)   // la voix tient sa note
            off.push_back (100.0 * std::abs (b.outMidi - b.noteMidi));
    }
    if (! off.empty())
    {
        std::nth_element (off.begin(), off.begin() + (long) off.size() / 2, off.end());
        r.offCents = off[off.size() / 2];
    }
    for (float x : left) r.rms += (double) x * x;
    r.rms = std::sqrt (r.rms / (double) left.size());
    return r;
}

int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok    " : "ÉCHEC ", what);
    failures += ok ? 0 : 1;
}
} // namespace

int main()
{
    const auto input = melody();
    for (float retune : { 0.0f, -3.0f, 20.0f })
    {
        VocalBoxAlgorithm onirique;
        NextAlgorithm next;
        const auto a = run (onirique, input, retune);
        const auto b = run (next, input, retune);
        std::printf ("Retune %.0f ms\n  ONIRIQUE : marche max %.2f demi-ton(s), note tenue à %.1f cents, niveau %.4f\n"
                     "  NEW      : marche max %.2f demi-ton(s), note tenue à %.1f cents, niveau %.4f\n",
                     retune, a.biggestJump, a.offCents, a.rms, b.biggestJump, b.offCents, b.rms);
        char what[200];
        if (retune <= 0.0f)
        {
            std::snprintf (what, sizeof (what), "NEW change de note sans saut franc (au plus la moitié de ceux d'ONIRIQUE)");
            check (b.biggestJump <= 0.5 * a.biggestJump, what);
        }
        else
            check (b.biggestJump <= a.biggestJump + 0.05, "NEW pas plus heurté qu'ONIRIQUE en correction naturelle");
        check (b.offCents <= 6.0, "NEW : notes tenues justes (à 6 cents près)");
        check (std::abs (20.0 * std::log10 (b.rms / a.rms)) < 0.5, "NEW : même niveau (à 0,5 dB près)");
    }
    std::printf (failures == 0 ? "\nTous les essais passent.\n" : "\n%d essai(s) en échec.\n", failures);
    return failures == 0 ? 0 : 1;
}
