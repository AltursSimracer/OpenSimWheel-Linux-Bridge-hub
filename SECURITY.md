# Security & Privacy Policy / Sicurezza e Privacy

## Core Principles / Principi Fondamentali
1. **Zero Data Collection (100% Local):** OpenSimWheel Hub processes sim-racing telemetry exclusively on your local machine and local LAN/Wi-Fi network. No analytics, trackers, or external telemetry servers are contacted.
2. **Least Privilege Execution:** The application runs strictly as a standard unprivileged user. It never asks for root/administrator passwords during normal startup.
3. **Scoped Permissions Only (Opt-In):**
   * **Linux USB HID / Serial:** Uses `udev` rules with `MODE="0660", TAG+="uaccess"` so only the physically logged-in desktop user can access connected steering wheels and MCU displays.
   * **Linux Direct Memory Telemetry (LMU / rF2):** Uses a scoped capability (`cap_sys_ptrace=ep`) applied exclusively to the `opensimwheel_hub` binary (opt-in) rather than lowering system-wide kernel protections (`ptrace_scope`).
   * **Windows Standalone Binaries:** Statically linked against the MSVC runtime (`/MT`) with standard user (`asInvoker`) privileges.

## Verifying Release Integrity / Verifica Integrità
Every official release includes a `SHA256SUMS.txt` file generated directly by GitHub Actions CI. You can verify downloaded binaries with:
```bash
sha256sum -c SHA256SUMS.txt
```

## Reporting a Vulnerability / Segnalazioni
If you discover a security issue, please open a private security advisory on GitHub or contact the maintainer directly before public disclosure.
