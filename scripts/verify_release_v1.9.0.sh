#!/usr/bin/env bash
set -euo pipefail

TAG="v1.9.0"

echo "[1/3] Controllo stato workflow GitHub Actions..."
gh run list --limit 3

echo ""
echo "[2/3] Verifica asset pubblicati nella release ${TAG}..."
ASSETS=$(gh release view "${TAG}" --json assets --jq '.assets[].name' 2>/dev/null || true)

if [[ -z "${ASSETS}" ]]; then
    echo "[ATTENZIONE] Nessun asset trovato per ${TAG} (build ancora in corso o non completata)."
    exit 1
fi

echo "${ASSETS}"
echo ""

HAS_TAR=$(echo "${ASSETS}" | grep -E '\.tar\.gz$' || true)
HAS_EXE=$(echo "${ASSETS}" | grep -E '\.zip$' || true)

if [[ -n "${HAS_TAR}" ]]; then
    echo "[OK] Pacchetto Linux trovato: ${HAS_TAR}"
else
    echo "[MANCANTE] Nessun file .tar.gz trovato nella release."
    exit 1
fi

if [[ -n "${HAS_EXE}" ]]; then
    echo "[OK] Eseguibile Windows trovato: ${HAS_EXE}"
else
    echo "[MANCANTE] Nessun file .exe trovato nella release."
    exit 1
fi

if [[ -f "RELEASE_NOTES_v1.9.0.md" ]]; then
    echo ""
    echo "[3/3] Aggiornamento note della release ${TAG}..."
    gh release edit "${TAG}" --notes-file RELEASE_NOTES_v1.9.0.md
    echo "[OK] Release ${TAG} verificata e aggiornata con successo."
fi
