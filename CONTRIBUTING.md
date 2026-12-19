## Contributor License Agreement (CLA) / Accordo sui Contributi

**English:**
By submitting a pull request, patch, or code contribution to **OpenSimWheel Hub**, you agree that your contribution is licensed under the project's open-source license and you grant the project maintainer (Alex) a perpetual, worldwide, non-exclusive, royalty-free, irrevocable license to use, modify, sublicense, and distribute your contribution as part of both open-source and commercial/proprietary editions of the software.

**Italiano:**
Inviando una pull request, patch o contributo di codice a **OpenSimWheel Hub**, accetti che il tuo contributo sia rilasciato sotto la licenza open source del progetto e concedi al manutentore del progetto (Alex) una licenza perpetua, mondiale, non esclusiva, gratuita e irrevocabile per utilizzare, modificare, concedere in sublicenza e distribuire il contributo sia nelle edizioni open-source sia nelle edizioni commerciali/proprietarie del software.

---

# Contributing & Maintaining OpenSimWheel Hub

Thank you for your interest in **OpenSimWheel Hub**!

This project was created to bridge Windows/Proton Shared Memory and native process telemetry directly to **F1-UDP compatible steering wheels and displays** (such as Thrustmaster SF1000, custom ESP32/VoCore DDUs, and mobile/tablet dashboard apps), **USB HID peripherals**, **Serial MCUs / Arduino UNO Q**, and the built-in **Web Live Dash**, with near-zero CPU overhead (~0.1% idle) and without SimHub or Wine dependencies.

## Looking for Co-Maintainers
The creator is actively looking for experienced **C++20 / Python / Linux & Windows developers** who would like to adopt, co-maintain, or expand this repository. If you want to take ownership of new features, hardware profiles, or long-term maintenance, feel free to open an Issue or Pull Request!

## Priority Areas for Improvement
1. **Cross-Simulator Lap Delta & Sector Timing:** Implement a unified, accurate live lap delta calculation across all 7 supported simulators inside the C++20 core (`cpp/`).
2. **Extended Telemetry & New Simulators:** Add Brake Temperatures, live sector deltas, and native adapters for additional titles (such as Automobilista 2, EA SPORTS WRC, or iRacing) on both Linux and Windows.
3. **Additional Hardware & USB HID Protocols:** Expand native C++20 output adapters for Nextion serial/USB displays, addressable LED strips, or Moza, Simagic, and Fanatec USB HID telemetry protocols.
4. **Thrustmaster SF1000 ERS Bar Investigation:** Investigate whether specific F1 2020/2023 UDP packet flags or car telemetry fields enable the hardware ERS bar on the SF1000 display.

## Coding Guidelines
- **C++20 Core (`cpp/`):** Keep the telemetry loop deterministic at 100Hz with minimal allocations (relying on PMR memory management) and verify changes against the automated unit test suite (`./cpp/build/test_osw`).
- **Modular Simulator & Output Isolation:** Keep simulator readers and hardware output routers decoupled so changes to one game or peripheral do not affect others.
- **Zero-Friction Dependencies:** Rely on standard C++20 / CMake + Dear ImGui for the native hub, and Python 3 standard library (`mmap`, `struct`, `socket`, `http.server`, `configparser`) for legacy/helper scripts.
- **Validation Before Submitting:** Build cleanly in `Release` mode on Linux (`./avvia_cpp.sh`) or Windows (`install_windows.ps1`), test bash scripts with `bash -n`, and check Python files with `python3 -m py_compile`.



