cmake_minimum_required(VERSION 3.22)

# Banc de test du moteur audio, sans JUCE : se configure et se compile en
# quelques secondes. Voir README.md à la racine pour les commandes.
project(OniriqueTunerEngineTest LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(engine_test
    engine_test.cpp
    ../Source/DSP/PitchDetector.cpp
    ../Source/DSP/PitchCorrector.cpp
    ../Source/DSP/TuneEngine.cpp
    ../Source/DSP/Vocoder.cpp)

target_include_directories(engine_test PRIVATE ../Source)

if(MSVC)
    target_compile_options(engine_test PRIVATE /utf-8 /W4)
endif()

# Les algorithmes de correction (ONIRIQUE, VOCALBOX) et la bascule de l'un à l'autre.
set(ONIRIQUE_ALGORITHM_SOURCES
    ../Source/DSP/PitchDetector.cpp
    ../Source/DSP/PitchCorrector.cpp
    ../Source/DSP/TuneEngine.cpp
    ../Source/DSP/Vocoder.cpp
    ../Source/DSP/vocalbox/PitchDetector.cpp
    ../Source/DSP/vocalbox/PitchCorrector.cpp
    ../Source/DSP/vocalbox/TuneEngine.cpp
    ../Source/DSP/next/PitchCorrector.cpp
    ../Source/DSP/next/TuneEngine.cpp
    ../Source/DSP/CorrectionAlgorithms.cpp
    ../Source/DSP/AlgorithmSwitch.cpp)

# vocalbox_equivalence : l'algorithme VOCALBOX doit sortir ce que sortait VOCALBOX (Tests/vocalbox_reference).
# algorithm_switch_test : changer d'algorithme pendant la lecture (et --bench : coût par bloc).
# next_test : NEW face à ONIRIQUE (transitions, justesse, niveau).
foreach(test vocalbox_equivalence algorithm_switch_test next_test)
    add_executable(${test} ${test}.cpp ${ONIRIQUE_ALGORITHM_SOURCES})
    target_include_directories(${test} PRIVATE ../Source)
    target_compile_definitions(${test} PRIVATE VOCALBOX_REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/vocalbox_reference")
    if(MSVC)
        target_compile_options(${test} PRIVATE /utf-8 /W4)
    endif()
endforeach()

# Réécrire les références : avec les sources ORIGINALES du TUNER de VOCALBOX (voir make_vocalbox_reference.cpp).
set(VOCALBOX_TUNE_DIR "" CACHE PATH "Source/DSP/tune de VOCALBOX au commit 77b3bf4 (avec voice_model.h à côté ou dans Tests/tune)")
if(VOCALBOX_TUNE_DIR)
    add_executable(make_vocalbox_reference make_vocalbox_reference.cpp
        ${VOCALBOX_TUNE_DIR}/PitchDetector.cpp
        ${VOCALBOX_TUNE_DIR}/PitchCorrector.cpp
        ${VOCALBOX_TUNE_DIR}/TuneEngine.cpp
        ${VOCALBOX_TUNE_DIR}/Vocoder.cpp)
    # les en-têtes de VOCALBOX d'abord : TuneEngine.h est le sien, pas celui d'ONIRIQUE TUNER
    target_include_directories(make_vocalbox_reference PRIVATE ${VOCALBOX_TUNE_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    if(MSVC)
        target_compile_options(make_vocalbox_reference PRIVATE /utf-8 /W4)
    endif()
endif()
