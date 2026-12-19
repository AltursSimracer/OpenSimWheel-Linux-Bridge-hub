#!/usr/bin/env python3
import os, re, time, math, struct, socket, array

TARGET = ("127.0.0.1", 9005)
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

def find_rf2_pid():
    best_pid, best_rss = None, 0
    for p in os.listdir("/proc"):
        if not p.isdigit():
            continue
        try:
            cmd = open(f"/proc/{p}/cmdline", "rb").read().decode("utf-8", "ignore")
            if "rFactor2.exe" in cmd and "reaper" not in cmd and "proton" not in cmd and "pv-adverb" not in cmd:
                rss = int(open(f"/proc/{p}/statm").read().split()[1])
                if rss > best_rss:
                    best_rss, best_pid = rss, int(p)
        except Exception:
            pass
    return best_pid

def scan_engine_addr(pid):
    maps_path = f"/proc/{pid}/maps"
    mem_path = f"/proc/{pid}/mem"
    if not os.path.exists(maps_path):
        return None
    regions = []
    with open(maps_path, "r") as f:
        for line in f:
            m = re.match(r"^([0-9a-f]+)-([0-9a-f]+)\s+rw-p\s+", line)
            if m:
                s, e = int(m.group(1), 16), int(m.group(2), 16)
                sz = (e - s) & ~7
                if 0x10000 <= sz <= 0x8000000:
                    regions.append((s, sz))

    with open(mem_path, "rb", buffering=0) as mem:
        for s, sz in regions:
            try:
                mem.seek(s)
                raw = mem.read(sz)
            except Exception:
                continue
            arr = array.array("d")
            arr.frombytes(raw)
            n = len(arr)
            # Firma univoca rF2: 3 double identici a -19 (-152B) e 3 identici a -9 (-72B) = max_rps
            for i in range(20, n - 4):
                m0 = arr[i - 19]
                if 450.0 <= m0 <= 2300.0 and math.isfinite(m0):
                    if arr[i - 18] == m0 and arr[i - 17] == m0 and arr[i - 9] == m0 and arr[i - 8] == m0 and arr[i - 7] == m0:
                        rpm_rps = arr[i]
                        if 40.0 <= rpm_rps <= m0 * 1.15 and math.isfinite(rpm_rps):
                            return s + i * 8
    return None

pid = None
eng_addr = None

while True:
    if pid is None or not os.path.exists(f"/proc/{pid}/mem"):
        pid = find_rf2_pid()
        eng_addr = None
        if pid is None:
            time.sleep(1.5)
            continue

    if eng_addr is None:
        eng_addr = scan_engine_addr(pid)
        if eng_addr is None:
            time.sleep(1.0)
            continue

    try:
        with open(f"/proc/{pid}/mem", "rb", buffering=0) as mem:
            mem.seek(eng_addr - 152)
            chunk = mem.read(224)
        max_rps, = struct.unpack_from("<d", chunk, 0)
        rpm_rps, = struct.unpack_from("<d", chunk, 152)
        gear_12, = struct.unpack_from("<i", chunk, 164)

        if not (450.0 <= max_rps <= 2300.0 and 30.0 <= rpm_rps <= max_rps * 1.2):
            eng_addr = None
            continue

        rpm = int(round(rpm_rps * 9.5492966))
        max_rpm = int(round(max_rps * 9.5492966))
        gear = gear_12 if -1 <= gear_12 <= 8 else 0
        ac_gear = max(0, min(10, gear + 1))

        msg = struct.pack(
            "<4siififfiiiiiiifffffffffffffffiifi14f",
            b"ACSM",
            rpm,
            max_rpm,
            0.0,
            ac_gear,
            50.0,
            100.0,
            0, 0, 0, 0, 0, 1, 1, 0.0,
            75.0, 75.0, 75.0, 75.0,
            22.0, 26.0,
            26.0, 26.0, 26.0, 26.0,
            100.0, 100.0, 100.0, 100.0,
            0, 0, 0.55, 0,
            *([0.0] * 14),
        )
        sock.sendto(msg, TARGET)
    except Exception:
        eng_addr = None
        time.sleep(0.3)

    time.sleep(0.01)
