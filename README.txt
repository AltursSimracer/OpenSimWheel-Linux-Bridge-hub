====================================================================
OPEN SIM WHEEL HUB - ANTIVIRUS / DEFENDER NOTICE (FALSE POSITIVE)
====================================================================

Because OpenSimWheel Hub is an independent, unsigned C++20 application
that reads simulator shared memory, opens local UDP ports, and
communicates with USB HID devices, some antivirus engines (such as
Fortinet on VirusTotal) or Windows SmartScreen may trigger a generic
heuristic warning (e.g., W64/MALD2.HXWS!tr).

THIS IS A KNOWN FALSE POSITIVE: the full source code is open and
verifiable on GitHub and contains no malicious code.
Repository: https://github.com

HOW TO RESOLVE / BYPASS THE WARNING ON WINDOWS:
1. Windows SmartScreen ("Windows protected your PC"):
   Click "More info" -> "Run anyway".

2. Windows Security (Windows Defender):
   - Open "Windows Security" -> "Virus & threat protection"
   - Click "Manage settings"
   - Scroll down to "Exclusions" -> "Add or remove exclusions"
   - Click "Add an exclusion" -> "Folder" and select the
     OpenSimWheel Hub folder.

3. Third-party Antivirus (Avast, AVG, Bitdefender, Kaspersky, etc.):
   Open your antivirus "Quarantine", restore the executable, and add
   it to your exceptions/whitelist.
====================================================================
