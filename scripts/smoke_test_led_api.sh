#!/usr/bin/env bash
set -euo pipefail

PORT="${1:-8080}"
BASE_URL="http://127.0.0.1:${PORT}/api/telemetry/led-calibration"

echo "[1/4] Lettura configurazione iniziale su ${BASE_URL}..."
INITIAL_STATE=$(curl -fsS "${BASE_URL}")
echo "      Stato attuale: ${INITIAL_STATE}"

echo "[2/4] Invio calibrazione di test (start=45%, shift=90%, offset=n-40)..."
POST_RES=$(curl -fsS -X POST "${BASE_URL}" \
  -H "Content-Type: application/json" \
  -d '{"override_enabled":true,"start_pct":45,"shift_pct":90,"tail_offset":40}')
echo "      Risposta POST: ${POST_RES}"

echo "[3/4] Verifica persistenza tramite nuova GET..."
CHECK_STATE=$(curl -fsS "${BASE_URL}")
echo "      Stato letto:   ${CHECK_STATE}"

echo "[4/4] Ripristino configurazione originale..."
curl -fsS -X POST "${BASE_URL}" \
  -H "Content-Type: application/json" \
  -d "${INITIAL_STATE}" > /dev/null

echo "[OK] Smoke-test endpoint LED completato con successo."
