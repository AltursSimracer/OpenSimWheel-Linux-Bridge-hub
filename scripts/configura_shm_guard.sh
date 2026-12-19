#!/usr/bin/env bash
set -euo pipefail

USER_NAME="${SUDO_USER:-$USER}"
echo "Installazione helper /usr/local/bin/osw-shm-ctl per l'utente: $USER_NAME"
echo "Questo permette a OpenSimWheel HUB 2 (solo se autorizzato dal popup) di impostare:"
echo "  - kernel.yama.ptrace_scope = 0 quando Hub + Gioco sono aperti"
echo "  - kernel.yama.ptrace_scope = 1 appena uno dei due si chiude"

sudo tee /usr/local/bin/osw-shm-ctl >/dev/null << 'EOS'
#!/usr/bin/env bash
case "${1:-}" in
    open)  exec /sbin/sysctl -w kernel.yama.ptrace_scope=0 >/dev/null ;;
    close) exec /sbin/sysctl -w kernel.yama.ptrace_scope=1 >/dev/null ;;
    *)     echo "Uso: osw-shm-ctl {open|close}" >&2; exit 1 ;;
esac
EOS

sudo chmod 755 /usr/local/bin/osw-shm-ctl
sudo chown root:root /usr/local/bin/osw-shm-ctl

echo "$USER_NAME ALL=(root) NOPASSWD: /usr/local/bin/osw-shm-ctl open, /usr/local/bin/osw-shm-ctl close" | sudo tee /etc/sudoers.d/opensimwheel-shm >/dev/null
sudo chmod 440 /etc/sudoers.d/opensimwheel-shm
echo "[OK] Configurazione SHM Guard completata!"
