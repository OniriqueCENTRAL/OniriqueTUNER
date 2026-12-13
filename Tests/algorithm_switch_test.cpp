// Changer d'algorithme pendant la lecture, comme dans un hôte : blocs de toutes les tailles, réglages relus à chaque
// bloc. Vérifie qu'aucune mémoire n'est allouée dans process(), que la sortie reste celle de l'ancien algorithme
// jusqu'au fondu, que le fondu ne fait ni clic ni trou, qu'aucune note du vocodeur ne reste bloquée et que la latence
// ne bouge pas. `--bench` mesure le coût de chaque algorithme par bloc ; `--out=<dossier>` y écrit les bascules
// rendues (switch_hq.f32, switch_live.f32 : float 32 bits, 44,1 kHz, stéréo entrelacée) pour les écouter ;
// `--in=<fichier.f32>` remplace la voix de synthèse par une vraie prise (float 32 bits mono).

#include "DSP/AlgorithmSwitch.h"
#include "vocalbox_cases.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using namespace onirique::tune;

//==============================================================================
// Compteur d'allocations : toute allocation faite pendant que `counting` est vrai est comptée.
namespace
{
    std::atomic<bool> counting { false };
    std::atomic<long> allocations { 0 };
}

void* operator new (std::size_t size)
{
    if (counting.load (std::memory_order_relaxed))
        allocations.fetch_add (1, std::memory_order_relaxed);
    if (void* p = std::malloc (size > 0 ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t size) { return operator new (size); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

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

    struct Blocks
    {
        std::uint32_t state = 777;
        int next()
        {
            state = state * 1664525u + 1013904223u;
            return 1 + (int) ((state >> 8) % 1024u);
        }
    };

    struct Change { int atSample; int algorithm; };

    struct Result
    {
        std::vector<float> left, right;
        std::vector<int> latency;            // latence annoncée à chaque bloc
        int notesLeftOn = 0;                 // notes du vocodeur jamais éteintes
        int malformedNotes = 0;              // note éteinte qui n'était pas allumée, ou allumée deux fois
        int notesPlayed = 0;
        std::vector<int> started;            // début du bloc où chaque bascule a commencé (préchauffage)
        std::vector<int> finished;           // fin du bloc où elle s'est terminée (fondu fini)
    };

    /** Joue le signal par blocs au hasard, en changeant d'algorithme aux instants donnés. */
    Result play (const std::vector<float>& inLeft, const std::vector<float>& inRight, const EngineParams& p,
                 int startAlgorithm, const std::vector<Change>& changes)
    {
        AlgorithmSwitch s;
        s.setParams (p, startAlgorithm);
        s.prepare (vbcases::sampleRate, 1024);

        Result r { inLeft, inRight, {}, 0, 0 };
        bool on[128] = {};
        int algorithm = startAlgorithm;
        Blocks blocks;

        const int total = (int) inLeft.size();
        for (int start = 0; start < total;)
        {
            const int n = std::min (blocks.next(), total - start);
            for (const auto& c : changes)
                if (c.atSample >= start && c.atSample < start + n)
                    algorithm = c.algorithm;

            float* ch[2] = { r.left.data() + start, r.right.data() + start };
            const bool wasSwitching = s.isSwitching();
            const int wasActive = s.getActiveAlgorithm();
            counting = true;
            s.setParams (p, algorithm);
            s.process (ch, 2, n);
            counting = false;
            if (! wasSwitching && algorithm != wasActive)
                r.started.push_back (start);
            if (s.getActiveAlgorithm() != wasActive)
                r.finished.push_back (start + n);
            r.latency.push_back (s.getLatencySamples());

            for (int i = 0; i < s.getNumNoteEvents(); ++i)
            {
                const auto& e = s.getNoteEvents()[i];
                if (e.note < 0 || e.note > 127 || on[e.note] == e.on)
                    ++r.malformedNotes;
                else
                    on[e.note] = e.on;
                r.notesPlayed += e.on ? 1 : 0;
            }
            start += n;
        }

        for (bool b : on)
            r.notesLeftOn += b ? 1 : 0;
        return r;
    }

    /** Ce que sort un algorithme seul, préparé à neuf et démarré à l'échantillon `from` (zéros avant), avec les mêmes
        blocs que play() : la voix « mono » de VOCALBOX se décide bloc par bloc. */
    std::pair<std::vector<float>, std::vector<float>> startedAt (int algorithm, const std::vector<float>& inLeft, const std::vector<float>& inRight,
                                                                 const EngineParams& p, int from)
    {
        VocalBoxAlgorithm onirique;   // ONIRIQUE (0)
        NextAlgorithm vocalbox;       // NEW (1)
        CorrectionAlgorithm& a = algorithm == 0 ? (CorrectionAlgorithm&) onirique : (CorrectionAlgorithm&) vocalbox;
        a.setParams (p);
        a.prepare (vbcases::sampleRate);

        std::vector<float> left (inLeft.size(), 0.0f), right (inRight.size(), 0.0f);
        std::copy (inLeft.begin() + from, inLeft.end(), left.begin() + from);
        std::copy (inRight.begin() + from, inRight.end(), right.begin() + from);
        Blocks blocks;
        for (int start = 0; start < (int) left.size();)
        {
            const int n = std::min (blocks.next(), (int) left.size() - start);
            if (start >= from)
            {
                float* ch[2] = { left.data() + start, right.data() + start };
                a.setParams (p);
                a.process (ch, 2, n);
            }
            start += n;
        }
        return { left, right };
    }

    bool rangeEqual (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
    {
        return std::equal (a.begin() + from, a.begin() + to, b.begin() + from);
    }

    double rms (const std::vector<float>& a, int from, int length)
    {
        double sum = 0.0;
        for (int i = from; i < from + length; ++i)
            sum += (double) a[(size_t) i] * a[(size_t) i];
        return std::sqrt (sum / length);
    }

    /** La plus forte « cassure » (dérivée seconde) entre deux indices : un clic s'y voit tout de suite. */
    double roughest (const std::vector<float>& a, int from, int to)
    {
        double worst = 0.0;
        for (int i = std::max (from, 2); i < to; ++i)
            worst = std::max (worst, (double) std::abs (a[(size_t) i] - 2.0f * a[(size_t) i - 1] + a[(size_t) i - 2]));
        return worst;
    }

    bool firstSamplesEqual (const std::vector<float>& a, const std::vector<float>& b, int count)
    {
        return std::memcmp (a.data(), b.data(), sizeof (float) * (size_t) count) == 0;
    }

    //==========================================================================
    void bench (const std::vector<float>& voice)
    {
        std::printf ("\nCoût par bloc de 512 échantillons à 44,1 kHz (11,61 ms de son), voix chantée, moyenne sur 30 s :\n");
        constexpr int block = 512;
        const int total = (int) (30.0 * vbcases::sampleRate);

        for (bool hq : { false, true })
        {
            for (int channels : { 1, 2 })
            {
                for (int algorithm = -1; algorithm < numAlgorithms; ++algorithm)
                {
                    // algorithm = -1 : les deux en même temps, comme pendant une bascule (préchauffage + fondu).
                    EngineParams p;
                    p.hq = hq;
                    p.inputType = 2;
                    p.noteMask = vbcases::bbMinor;
                    p.retuneMs = 0.0f;

                    AlgorithmSwitch s;
                    s.setParams (p, std::max (0, algorithm));
                    s.prepare (vbcases::sampleRate, block);

                    std::vector<float> left ((size_t) block), right ((size_t) block);
                    double seconds = 0.0, worst = 0.0;
                    int blocks = 0, current = std::max (0, algorithm);
                    for (int start = 0; start + block <= total; start += block)
                    {
                        for (int i = 0; i < block; ++i)
                        {
                            const float v = voice[(size_t) ((start + i) % (int) voice.size())];
                            left[(size_t) i] = v;
                            right[(size_t) i] = 0.8f * v;   // vraie stéréo : chaque algorithme accorde les deux canaux
                        }
                        if (algorithm < 0 && ! s.isSwitching())
                            current = 1 - current;   // une bascule de plus dès que la précédente est finie

                        float* ch[2] = { left.data(), right.data() };
                        const auto t0 = std::chrono::steady_clock::now();
                        s.setParams (p, current);
                        s.process (ch, channels, block);
                        const double dt = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                        if (algorithm >= 0 || s.isSwitching())
                        {
                            seconds += dt;
                            worst = std::max (worst, dt);
                            ++blocks;
                        }
                    }

                    const double mean = seconds / std::max (1, blocks);
                    std::printf ("  %-4s %-6s %-22s %7.1f µs/bloc (%.2f %% du temps réel), pire bloc %7.1f µs, latence %d éch.\n",
                                 hq ? "HQ" : "LIVE", channels == 1 ? "mono" : "stéréo",
                                 algorithm < 0 ? "pendant une bascule" : algorithmNames[algorithm],
                                 mean * 1.0e6, 100.0 * mean / (block / vbcases::sampleRate), worst * 1.0e6, s.getLatencySamples());
                }
            }
        }
    }
}

int main (int argc, char** argv)
{
    auto voiceTake = vbcases::readFloats (vbcases::path (VOCALBOX_REFERENCE_DIR, "voice_in"));
    bool ownTake = false;   // --in=<fichier.f32> : une autre prise (float 32 bits mono), jouée telle quelle
    for (int i = 1; i < argc; ++i)
        if (std::strncmp (argv[i], "--in=", 5) == 0)
        {
            voiceTake = vbcases::readFloats (argv[i] + 5);
            ownTake = true;
        }
    if (voiceTake.empty())
    {
        std::printf ("voice_in.f32 introuvable dans %s\n", VOCALBOX_REFERENCE_DIR);
        return 1;
    }

    std::string outDir;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--bench") == 0)
        {
            bench (voiceTake);
            return 0;
        }
        if (std::strncmp (argv[i], "--out=", 6) == 0)
            outDir = argv[i] + 6;
    }

    // Trois secondes de voix (la prise de 1 s, trois fois), en vraie stéréo.
    std::vector<float> left, right;
    for (int k = 0; k < (ownTake ? 1 : 3); ++k)
        left.insert (left.end(), voiceTake.begin(), voiceTake.end());
    for (float v : left)
        right.push_back (0.8f * v);

    const int fs = (int) vbcases::sampleRate;
    const int window = fs / 100;   // 10 ms

    for (bool hq : { true, false })
    {
        EngineParams p;
        p.hq = hq;
        p.inputType = 2;
        p.noteMask = vbcases::bbMinor;
        p.retuneMs = 0.0f;

        std::printf ("Bascule en %s\n", hq ? "HQ" : "LIVE");
        char what[256];
        const auto onlyOnirique = play (left, right, p, 0, {});
        const auto onlyVocalbox = play (left, right, p, 1, {});

        // Le test n'a de sens que si les deux algorithmes ne sortent pas la même chose.
        double differs = 0.0;
        for (size_t i = 0; i < left.size(); ++i)
            differs += std::pow ((double) onlyOnirique.left[i] - onlyVocalbox.left[i], 2.0);
        differs = std::sqrt (differs / (double) left.size());
        std::snprintf (what, sizeof (what), "les deux algorithmes sortent des sons différents (écart efficace %.4f)", differs);
        check (differs > 1.0e-3, what);

        allocations = 0;
        const int there = fs * 4 / 10, back = fs * 17 / 10;   // 0,4 s : vers VOCALBOX ; 1,7 s : retour à ONIRIQUE
        const auto switched = play (left, right, p, 0, { { there, 1 }, { back, 0 } });

        std::snprintf (what, sizeof (what), "aucune allocation dans process() (%ld comptée(s))", allocations.load());
        check (allocations.load() == 0, what);
        check (switched.started.size() == 2 && switched.finished.size() == 2, "deux bascules commencées et terminées");

        // Pour chaque bascule : l'ancien algorithme tel qu'il continuerait, le nouveau tel qu'il démarre à cet instant.
        const int warm = AlgorithmSwitch::latencyFor (fs, hq, 2, 1) + (int) (AlgorithmSwitch::warmSeconds * fs);
        const auto toVocalbox = play (left, right, p, 0, { { there, 1 } });
        bool before = true, after = true, smooth = true, level = true;
        for (size_t k = 0; k < switched.started.size() && k < switched.finished.size() && k < 2; ++k)
        {
            const int from = switched.started[k], to = switched.finished[k];
            const int next = k + 1 < switched.started.size() ? switched.started[k + 1] : (int) left.size();
            const auto& outgoing = k == 0 ? onlyOnirique : toVocalbox;
            const auto incoming = startedAt (k == 0 ? 1 : 0, left, right, p, from);

            // Jusqu'au fondu (après la latence + 120 ms de préchauffage), on entend l'ancien algorithme, au bit près.
            before = before && rangeEqual (switched.left, outgoing.left, 0, from + warm) && rangeEqual (switched.right, outgoing.right, 0, from + warm);
            // Fondu fini : exactement le nouvel algorithme, comme s'il avait démarré seul à l'instant de la bascule. Vérifiable
            // au bit près à la première bascule seulement : un moteur qui a déjà tourné garde son horloge à son reset()
            // (TuneEngine::restart, voulu), donc ses repères d'analyse ne tombent pas sur les mêmes échantillons qu'un
            // moteur neuf ; sa sortie est équivalente, pas identique.
            if (k == 0)
                after = after && rangeEqual (switched.left, incoming.first, to, next) && rangeEqual (switched.right, incoming.second, to, next);

            // Le fondu lui-même : ni clic, ni trou, ni bosse par rapport aux deux sorties qu'il mélange.
            const int lo = from + warm, hi = to;
            const double reference = std::max (roughest (outgoing.left, lo, hi), roughest (incoming.first, lo, hi));
            const double got = roughest (switched.left, lo, hi);
            std::printf ("    bascule %d : fondu de %.3f à %.3f s, cassure max %.4f (dans les deux sorties : %.4f)\n",
                         (int) k + 1, (double) lo / fs, (double) hi / fs, got, reference);
            // 1,5 : ONIRIQUE et NEW sont deux versions du même moteur, presque la même voix mais pas en phase (jusqu’'à une
            // corrélation de -0,55 mesurée) : la compensation du fondu monte alors vers +6 dB et le mélange, au milieu du
            // fondu, est plus « nerveux » que chacune des deux sorties, sans cassure (un clic dépasse de loin ce seuil).
            smooth = smooth && got <= 1.5 * reference + 1.0e-4;

            for (int w = lo; w + window / 2 <= hi; w += window / 2)   // tranches de 5 ms
            {
                const double a = rms (outgoing.left, w, window / 2), b = rms (incoming.first, w, window / 2);
                const double got5 = rms (switched.left, w, window / 2);
                if (got5 < 0.75 * std::min (a, b) - 1.0e-4 || got5 > 1.33 * std::max (a, b) + 1.0e-4)   // ±2,5 dB
                {
                    std::printf ("    niveau hors des deux sorties à %.3f s : %.4f (ancienne %.4f, nouvelle %.4f)\n", (double) w / fs, got5, a, b);
                    level = false;
                }
            }
        }
        check (before, "jusqu'au fondu : la sortie de l'ancien algorithme, au bit près");
        check (after, "après le fondu : exactement la sortie du nouvel algorithme (démarré seul au même instant)");
        check (smooth, "fondu sans clic (pas de cassure plus forte que dans les deux sorties mélangées)");
        check (level, "fondu sans trou ni bosse (à ±2,5 dB des deux sorties, par tranches de 5 ms)");

        const bool steadyLatency = std::all_of (switched.latency.begin(), switched.latency.end(),
                                                [&] (int l) { return l == switched.latency.front(); });
        check (steadyLatency, "latence inchangée pendant et après les bascules");

        // Un retour au choix d'avant pendant le préchauffage n'a rien changé : la sortie reste celle d'ONIRIQUE.
        const auto cancelled = play (left, right, p, 0, { { there, 1 }, { there + warm / 3, 0 } });
        check (cancelled.left == onlyOnirique.left && cancelled.right == onlyOnirique.right,
               "bascule annulée pendant le préchauffage : sortie d'ONIRIQUE intacte");

        // Bascules répétées très vite (toutes les 50 ms) : toujours aucun clic ni allocation.
        std::vector<Change> rapid;
        for (int k = 1; k * fs / 20 < (int) left.size(); ++k)
            rapid.push_back ({ k * fs / 20, k % 2 });
        allocations = 0;
        const auto hammered = play (left, right, p, 0, rapid);
        const double referenceRough = std::max (roughest (onlyOnirique.left, 0, (int) left.size()), roughest (onlyVocalbox.left, 0, (int) left.size()));
        std::snprintf (what, sizeof (what), "bascules toutes les 50 ms : cassure max %.4f (sans bascule %.4f), %ld allocation(s)",
                       roughest (hammered.left, 0, (int) left.size()), referenceRough, allocations.load());
        check (roughest (hammered.left, 0, (int) left.size()) <= 1.25 * referenceRough + 1.0e-4 && allocations.load() == 0, what);

        // Vocodeur en marche : chaque note allumée est éteinte, même à travers les bascules.
        EngineParams vocoder = p;
        vocoder.vocoder = true;
        auto withTail = left, withTailRight = right;
        withTail.resize (withTail.size() + (size_t) fs, 0.0f);   // une seconde de silence : le vocodeur se tait
        withTailRight.resize (withTail.size(), 0.0f);
        const auto midi = play (withTail, withTailRight, vocoder, 0, { { there, 1 }, { back, 0 }, { back + fs / 2, 1 } });
        std::snprintf (what, sizeof (what), "vocodeur : %d note(s) jouée(s), %d bloquée(s), %d mal formée(s)", midi.notesPlayed, midi.notesLeftOn, midi.malformedNotes);
        check (midi.notesPlayed > 0 && midi.notesLeftOn == 0 && midi.malformedNotes == 0, what);

        // Pour écouter : la bascule rendue (float 32 bits, 44,1 kHz, stéréo entrelacée).
        if (! outDir.empty())
        {
            std::vector<float> interleaved;
            for (size_t i = 0; i < switched.left.size(); ++i)
            {
                interleaved.push_back (switched.left[i]);
                interleaved.push_back (switched.right[i]);
            }
            vbcases::writeFloats (outDir + (hq ? "/switch_hq.f32" : "/switch_live.f32"), interleaved);
        }
    }

    std::printf (failures == 0 ? "\nTous les essais passent.\n" : "\n%d essai(s) en échec.\n", failures);
    return failures == 0 ? 0 : 1;
}
