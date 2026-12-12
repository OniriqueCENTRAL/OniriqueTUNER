#pragma once

// Les signaux et les réglages du test d'équivalence avec VOCALBOX, partagés par :
// - make_vocalbox_reference.cpp : compilé avec les sources ORIGINALES du TUNER de VOCALBOX (dépôt OniriqueVocalbox,
//   commit 77b3bf4, Source/DSP/tune), branchées comme dans VOCALBOX ; il écrit les sorties de référence ;
// - vocalbox_equivalence.cpp : passe les mêmes signaux, avec les mêmes réglages, dans l'algorithme VOCALBOX
//   d'ONIRIQUE TUNER et compare à ces références.
// Aucun en-tête de moteur ici : chacun des deux programmes traduit CaseSettings pour le sien.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace vbcases
{

constexpr double sampleRate = 44100.0;
constexpr int blockSize = 512;
constexpr double seconds = 1.0;
constexpr int numSamples = (int) (sampleRate * seconds);

/** Classes de hauteur (0 = do) -> masque de notes. */
inline std::uint16_t maskOf (std::initializer_list<int> pitchClasses)
{
    std::uint16_t mask = 0;
    for (int pc : pitchClasses)
        mask = (std::uint16_t) (mask | (1u << (pc % 12)));
    return mask;
}

inline const std::uint16_t cMajor = maskOf ({ 0, 2, 4, 5, 7, 9, 11 });
inline const std::uint16_t bbMinor = maskOf ({ 10, 0, 1, 3, 5, 6, 8 });

/** Les réglages du module TUNER de VOCALBOX (voir sa classe Tuner dans ModularChain.h). */
struct CaseSettings
{
    const char* name = "";
    bool voiceInput = true;      // false = sinus désaccordé
    bool hq = true;
    int inputType = 2;           // 0 soprano, 1 alto / ténor, 2 baryton / basse
    std::uint16_t noteMask = 0x0fff;
    float retuneMs = 0.0f;       // comme dans VOCALBOX : de -3 (accroche anticipée) à 400
    float humanize = 0.0f;       // 0..1
    float flex = 0.0f;           // 0..1
    float vibrato = 0.0f;        // -1..1
    float mix = 1.0f;            // 0..1
};

inline std::vector<CaseSettings> cases()
{
    std::vector<CaseSettings> list;
    { CaseSettings c; c.name = "sine_hq_retune0"; c.voiceInput = false; c.inputType = 1; c.noteMask = cMajor; list.push_back (c); }
    { CaseSettings c; c.name = "voice_hq_bbminor_retune0"; c.noteMask = bbMinor; list.push_back (c); }   // les réglages VOCALBOX de Nov
    { CaseSettings c; c.name = "voice_hq_snap3"; c.noteMask = bbMinor; c.retuneMs = -3.0f; list.push_back (c); }
    { CaseSettings c; c.name = "voice_hq_natural"; c.noteMask = cMajor; c.retuneMs = 40.0f; c.humanize = 0.3f; c.flex = 0.2f; c.vibrato = 0.25f; c.mix = 0.8f; list.push_back (c); }
    { CaseSettings c; c.name = "voice_live_retune20"; c.hq = false; c.inputType = 1; c.noteMask = cMajor; c.retuneMs = 20.0f; list.push_back (c); }
    return list;
}

/** Sinus riche (six harmoniques) désaccordé : sol 3 + 38 cents avec vibrato, glissé vers si bémol 3 - 30 cents. */
inline std::vector<float> detunedSine()
{
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> out ((size_t) numSamples, 0.0f);
    double phase = 0.0;
    for (int n = 0; n < numSamples; ++n)
    {
        const double t = (double) n / sampleRate;
        double midi = 55.38 + 0.2 * std::sin (2.0 * pi * 5.0 * t);
        if (t > 0.5)
        {
            const double k = std::min (1.0, (t - 0.5) / 0.1);
            midi += k * (57.7 - 55.38) + 0.05 * std::sin (2.0 * pi * 0.7 * t);
        }
        phase += 440.0 * std::pow (2.0, (midi - 69.0) / 12.0) / sampleRate;
        phase -= std::floor (phase);

        double s = 0.0;
        for (int h = 1; h <= 6; ++h)
            s += std::sin (2.0 * pi * h * phase) / h;

        const double fadeIn = std::clamp ((t - 0.05) / 0.02, 0.0, 1.0);
        const double fadeOut = std::clamp ((seconds - 0.03 - t) / 0.02, 0.0, 1.0);
        out[(size_t) n] = (float) (0.25 * s * fadeIn * fadeOut);
    }
    return out;
}

inline std::string path (const std::string& dir, const std::string& name)
{
    return dir + "/" + name + ".f32";
}

inline bool writeFloats (const std::string& file, const std::vector<float>& data)
{
    std::FILE* f = nullptr;
   #ifdef _MSC_VER
    if (fopen_s (&f, file.c_str(), "wb") != 0) f = nullptr;
   #else
    f = std::fopen (file.c_str(), "wb");
   #endif
    if (f == nullptr)
        return false;
    const bool ok = std::fwrite (data.data(), sizeof (float), data.size(), f) == data.size();
    std::fclose (f);
    return ok;
}

inline std::vector<float> readFloats (const std::string& file)
{
    std::vector<float> data;
    std::FILE* f = nullptr;
   #ifdef _MSC_VER
    if (fopen_s (&f, file.c_str(), "rb") != 0) f = nullptr;
   #else
    f = std::fopen (file.c_str(), "rb");
   #endif
    if (f == nullptr)
        return data;
    float buffer[4096];
    size_t got = 0;
    while ((got = std::fread (buffer, sizeof (float), 4096, f)) > 0)
        data.insert (data.end(), buffer, buffer + got);
    std::fclose (f);
    return data;
}

} // namespace vbcases
