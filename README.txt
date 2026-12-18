⚠️ Antivirus / Windows Defender Notice (False Positive)

Because OpenSimWheel Hub is an independent, unsigned C++20 application that reads simulator shared memory, opens local UDP ports, and communicates with USB HID devices, some antivirus engines (such as Fortinet on VirusTotal) or Windows SmartScreen may trigger a generic heuristic warning (e.g., W64/MALD2.HXWS!tr).
This is a known false positive. The executable is completely safe and contains no malicious code.

If your antivirus blocks the file:

1. Click "More info" -> "Run anyway" if prompted by Windows SmartScreen.
2. Add the OpenSimWheel Hub folder to your antivirus exclusions/whitelist if the .exe is quarantined.
