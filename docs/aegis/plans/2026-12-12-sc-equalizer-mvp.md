# Piano: SC Equalizer — MVP "Mix Imitator" (2026-12-12)

## Goal
Un VST3 che imita il bilancio spettrale di un brano: impara la curva spettrale di un riferimento (dal canale o da file), la salva come preset, e su un altro mix calcola e applica la correzione che porta il suo spettro verso il preset. Auto-match statico (scelta utente), con Amount 0–150% e bypass A/B.

## Architettura
Plugin VST3 (JUCE/CMake). Il processore orchestra tre motori:
- **SpectrumAnalyzer**: STFT continua (FFT 4096, hop 1024) → energia media per 31 bande log 20 Hz–20 kHz.
- **SpectralProfile**: curva appresa = forma normalizzata (indipendente dal livello), 31 valori + versione schema.
- **MatchEngine**: delta dB = target − corrente, clamp ±12 dB, smussatura adiacenze, soglia energia minima per banda.
- **BandEq**: cascata di biquad peaking (una per banda), guadagni statici scalati da Amount; stereo linked.
- **Preset**: JSON versionato (v:1), libreria interna + esporta/importa file.

## Tech Stack
C++20, JUCE 8 (FetchContent), VS2019 BuildTools (MSVC), CMake+Ninja in
`C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\`, git.
Fallback: se JUCE 8 non compila con MSVC v16, usare JUCE 7.0.12.

## Baseline / Authority Refs
Progetto greenfield, nessun baseline preesistente. Baseline di partenza creato in docs/aegis/baseline/.
Esistenza Check: nuova superficie = intero progetto; owner esistente = nessuno; decisione add-with-proof (prova = build + pluginval).

## Compatibilità
Formato preset JSON con campo "v": versioni future devono leggere v:1. Nessuna API pubblica oltre il formato preset.

## Change Necessity
Greenfield: nessun cambiamento esistente possibile; l'outcome richiesto è un programma nuovo. Minimum boundary = un plugin VST3 con i motori sopra.

## TDD Route
Mode: off (Aegis config + nessuna richiesta utente) → decision: **skipped**.
Postura: verifica post-cambio con build, target test DSP console (sweep sinusoidali per banda, normalizzazione, delta clamped) e pluginval come regression.

## Task (in ordine, inline)
1. **Scaffold**: CMakeLists.txt (juce_add_plugin, target VST3 + test console), Source/PluginProcessor minima (passthrough). *Verifica*: configure + build OK, .vst3 prodotto.
2. **Analisi**: Source/Analysis/SpectrumAnalyzer.{h,cpp}, SpectralProfile.{h,cpp}. *Verifica*: build + test target (sweep 100 Hz/B1k/8k concentra energia nelle bande attese; normalizzazione invariante di livello).
3. **Match + EQ**: Source/DSP/MatchEngine.{h,cpp}, BandEq.{h,cpp}. *Verifica*: test delta = target−corrente con clamp e smussatura; BandEq con guadagni 0 dB = passthrough entro ±0.1 dB.
4. **Preset + processor**: Source/Preset/SpectralPreset.{h,cpp} (JSON v:1, save/load/export/import), stati Learning/Analyzing/Idle, caricamento file (wav+mp3), parametri Amount, A/B. *Verifica*: build; round-trip JSON.
5. **GUI**: Source/UI/CurveDisplay (spettro live, target, correzione), bottoni Learn/Match/Load, Amount, A/B, combo preset. *Verifica*: build.
6. **Validazione**: build release + pluginval (download binario) + consegna all'utente per test in DAW. *Verifica*: pluginval senza errori; criteri di accettazione 1–2 testati dall'utente.

## Rischi
MSVC v16 vs JUCE 8 (fallback 7.0.12); permesso mp3 (flag JUCE_MP3_AUDIOFORMAT); segnali molto brevi/quiati (soglia + messaggio "no signal").

## Retirement
N/A greenfield. Lo stato A/B è runtime, non persistente.

## Risultato finale
.vst3 installabile + preset di esempio + istruzioni di test in DAW per l'utente.
