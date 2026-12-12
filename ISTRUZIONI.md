# SC Equalizer — Istruzioni

Equalizzatore "imitatore": impara il bilancio spettrale di un brano di riferimento e applica al mix corrente la correzione che lo avvicina a quello spettro.

## Installazione

1. Copia la cartella `Rilascio\SC Equalizer.vst3` in:
   `C:\Program Files\Common Files\VST3\`
   (serve conferma admin di Windows).
2. Riavvia il DAW e inserisci "SC Equalizer" come plugin su una traccia stereo.

Alternativa per i test: in Reaper puoi indicare anche una cartella extra (Options > Preferences > VST) e puntarla a `...\Projects\VST\SC Equalizer\Rilascio`.

## Uso

La GUI è una toolbar in alto con icone (passa il mouse per i tooltip) e un display grande con legenda: **in** (ciano acceso, spettro del segnale che entra), **out** (ciano tenue, spettro dopo la correzione — visibile solo con match attivo e A/B su B), **learned** (bianco, curva di riferimento), **correction** (verde, guadagni applicati).

1. **Impara** (icona cerchio) — sul brano di riferimento: la barra gialla riempie il **minimo di 3 secondi**, poi diventa verde e resta piena mentre il learning **continua finché vuoi** (la curva bianca si affina col tempo). Ferma con un secondo clic su Learn.
2. **Carica file** (icona cartella, facoltativo) — analizza un wav/mp3/aiff/flac da disco come riferimento.
3. **Match** (icona curve) — sul mix da bilanciare: premi Match **e poi Play nel DAW**: l'analisi conta solo i secondi con segnale reale (i silenzi non contano) fino a un massimo di 20, poi applica la correzione (curva verde); premendo di nuovo si applica subito quanto raccolto. Se dimentichi il Play, il plugin te lo dice: "Waiting for audio... press Play in the DAW".
4. **Dosaggio** — knob **Amount** (0–150%) e pulsante **B** per il confronto con/senza correzione.
5. **Live** (icona battito) — ri-match continuo: mentre suona il mix, il plugin si ricalibra da solo ogni ~0,5 s verso il riferimento, con guadagni che scivolano lentamente. Il trimmer giallo **Reactivity** regola la velocità: a sinistra lento e sicuro (1 s di ricalibrazione, glide 3 s), a destra reattivo (0,15 s, glide 0,4 s — segue meglio ma rischia respiro su passaggi che cambiano molto spettro). Si disattiva ri-premendo Live; lo stato Live e la reattività vengono salvati nel progetto.

## Preset

Gestiti via popup (la UI del plugin è in inglese):
- **Save** (icona floppy): salva il target con un nome (e opzione "Save and export").
- **Manage presets** (icona lista): load, delete o import da file.
- Libreria: `%APPDATA%\SC Equalizer\presets\` (file JSON `*.scpreset`), condivisibili con Export/Import.
- Risoluzione: 61 bande logaritmiche da 20 Hz a 20 kHz (~1/6 di ottava), un valore per banda nel preset. I preset vecchi (31 bande) vengono convertiti automaticamente all'apertura.

**Nota**: dopo aver aggiornato il plugin, riavvia il DAW (o ricarica il progetto) perché la nuova versione venga caricata.

## Limiti e dettagli

- Correzione statica (auto-match), non inseguimento live.
- Tetto di correzione: ±15 dB per banda; le bande sotto 30 Hz non vengono corrette.
- **Mid/Side**: il match corregge centro (M) e lati (S) indipendentemente — l'etichetta mostra "M+S" quando anche i lati sono corretti; materiale quasi-mono (side sotto -30 dB) viene lasciato in pace per non amplificare rumore.
- Le curve sono forme (indipendenti dal volume).
- Il match vale per la parte di brano analizzata: per brani molto dinamici valuta più preset (es. strofa/ritornello).

## Sviluppo

- Build: `powershell -File tools/build-targets.ps1 -RunTests` (VST3 + test DSP).
- Validazione: `tools/pluginval/pluginval.exe --strictness-level 5 "Rilascio/SC Equalizer.vst3"`.
- Piano e baseline in `docs/aegis/`.
