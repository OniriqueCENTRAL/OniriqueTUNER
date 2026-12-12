// Écrit les sorties de référence du test d'équivalence (Tests/vocalbox_reference) avec le TUNER ORIGINAL de VOCALBOX.
//
// Se compile contre les sources de VOCALBOX, pas contre celles d'ONIRIQUE TUNER :
//   git -C <OniriqueVocalbox> archive 77b3bf4 Source/DSP/tune Tests/tune/voice_model.h | tar -x -C <dossier>
//   cmake -S Tests -B build-tests -DVOCALBOX_TUNE_DIR=<dossier>/Source/DSP/tune
//   cmake --build build-tests --config Release --target make_vocalbox_reference
//   build-tests/Release/make_vocalbox_reference Tests/vocalbox_reference
//
// Le moteur est branché comme dans le module TUNER de VOCALBOX (Source/DSP/ModularChain.h, classe Tuner) : réglages
// relus à chaque bloc, voix mono sur deux canaux accordée une fois et recopiée.

#include "TuneEngine.h"      // celui de VOCALBOX (VOCALBOX_TUNE_DIR)
#include "voice_model.h"
#include "vocalbox_cases.h"

#include <algorithm>
#include <cstdio>

using namespace onirique;

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage : make_vocalbox_reference <dossier de sortie>\n");
        return 1;
    }
    const std::string dir = argv[1];

    // La voix : générée une fois ici puis enregistrée, pour que le test n'ait pas à refaire le même tirage au sort.
    voicemodel::Options options;
    options.seed = 3;
    auto voice = voicemodel::sing (vbcases::sampleRate, vbcases::seconds, options).audio;
    voice.resize ((size_t) vbcases::numSamples, 0.0f);
    if (! vbcases::writeFloats (vbcases::path (dir, "voice_in"), voice))
    {
        std::printf ("impossible d'écrire dans %s\n", dir.c_str());
        return 1;
    }
    const auto sine = vbcases::detunedSine();

    for (const auto& c : vbcases::cases())
    {
        tune::EngineParams p;
        p.hq = c.hq;
        p.inputType = c.inputType;
        p.noteMask = c.noteMask;
        p.retuneMs = c.retuneMs;
        p.hardTune = false;
        p.humanize = c.humanize;
        p.flex = c.flex;
        p.vibrato = c.vibrato;
        p.formant = false;
        p.mix = c.mix;

        tune::TuneEngine engine;
        engine.setParams (p);
        engine.prepare (vbcases::sampleRate);

        // Deux canaux identiques, comme une voix mono sur une piste stéréo de VOCALBOX : le module n'en accorde qu'un.
        std::vector<float> left = c.voiceInput ? voice : sine, right = left;
        bool monoRun = false;
        for (int start = 0; start < vbcases::numSamples; start += vbcases::blockSize)
        {
            const int n = std::min (vbcases::blockSize, vbcases::numSamples - start);
            float* ch[2] = { left.data() + start, right.data() + start };
            engine.setParams (p);

            bool same = true;
            for (int i = 0; i < n && same; ++i) same = std::abs (ch[0][i] - ch[1][i]) <= 1.0e-4f;
            if (! same && monoRun) engine.followFirstChannel();
            monoRun = same;
            engine.process (ch, same ? 1 : 2, n);
            if (same) std::copy (ch[0], ch[0] + n, ch[1]);
        }

        if (! vbcases::writeFloats (vbcases::path (dir, c.name), left))
            return 1;
        std::printf ("%-28s latence %d échantillons\n", c.name, engine.getLatencySamples());
    }
    return 0;
}
