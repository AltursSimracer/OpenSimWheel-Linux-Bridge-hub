import ctypes, struct, socket, time, math
import os, sys

k32 = ctypes.windll.kernel32
k32.OpenFileMappingW.restype = ctypes.c_void_p
k32.MapViewOfFile.restype = ctypes.c_void_p

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
DEST = ("127.0.0.1", 9009)


hMap = None
ptr = None

def connect_lmu():
    global hMap, ptr
    if ptr:
        return True
    hMap = k32.OpenFileMappingW(0x0004, False, "LMU_Data")
    if hMap:
        ptr = k32.MapViewOfFile(hMap, 0x0004, 0, 0, 0)
    return bool(ptr)


import urllib.request, json as _json

_cal_done = False
_off_tc, _off_abs, _off_map, _off_bb = -42, -40, -38, -132

def auto_calibrate_offsets(raw, idx):
    global _cal_done, _off_tc, _off_abs, _off_map, _off_bb
    if _cal_done:
        return
    try:
        req = urllib.request.urlopen("http://127.0.0.1:" + str(6397) + "/rest/garage/UIScreen/CarSetupOverview", timeout=0.35)
        data = _json.loads(req.read().decode("utf-8", errors="ignore"))
        def find_v(obj, keys):
            if isinstance(obj, dict):
                for k in keys:
                    if k in obj and isinstance(obj[k], dict):
                        v = obj[k].get("value")
                        if isinstance(v, (int, float)): return int(round(v))
                        sv = str(obj[k].get("stringValue", ""))
                        try: return int(round(float(sv)))
                        except Exception: pass
                for v in obj.values():
                    r = find_v(v, keys)
                    if r is not None: return r
            elif isinstance(obj, list):
                for item in obj:
                    r = find_v(item, keys)
                    if r is not None: return r
            return None

        exp_tc = find_v(data, ["VM_TRACTIONCONTROLMAP", "VM_TRACTION_CONTROL"])
        exp_abs = find_v(data, ["VM_ANTILOCKBRAKESYSTEMMAP", "VM_ANTILOCK_BRAKES"])
        if exp_tc is not None and raw[idx + _off_tc] != exp_tc:
            for cand in range(-80, -16, 2):
                if raw[idx + cand] == exp_tc:
                    _off_tc = cand
                    break
        if exp_abs is not None and raw[idx + _off_abs] != exp_abs:
            for cand in range(-80, -16, 2):
                if cand != _off_tc and raw[idx + cand] == exp_abs:
                    _off_abs = cand
                    break
        exp_map = find_v(data, ["VM_ENGINEMAP", "VM_ENGINE_MAP", "VM_FUEL_MIXTURE"])
        if exp_map is not None and raw[idx + _off_map] != exp_map:
            for cand in range(-80, -16, 2):
                if cand not in (_off_tc, _off_abs) and raw[idx + cand] == exp_map:
                    _off_map = cand
                    break
        _cal_done = True
    except Exception:
        pass

_locked_idx = -1
_human_confirmed = False

def _slot_score(raw, idx):
    try:
        max_rpm, = struct.unpack_from("<d", raw, idx - 264)
        if not (4500.0 <= max_rpm <= 22000.0):
            return 0
        gear, = struct.unpack_from("<i", raw, idx - 444)
        rpm, water_t = struct.unpack_from("<dd", raw, idx - 440)
        if not (-1 <= gear <= 8 and 0.0 <= rpm <= max_rpm * 1.08 and 20.0 <= water_t <= 170.0):
            return 0
        u_thr, u_brk, _, _ = struct.unpack_from("<dddd", raw, idx - 408)
        # Lo slot del giocatore ha gli input pedali grezzi (unfiltered) valorizzati
        if (0.02 <= u_thr <= 1.01) or (0.02 <= u_brk <= 1.01):
            return 2
        return 1
    except Exception:
        return 0

def find_player_idx(raw):
    global _locked_idx, _human_confirmed
    if _locked_idx > 0 and _slot_score(raw, _locked_idx) > 0:
        if _human_confirmed:
            return _locked_idx
    best_idx = -1
    for idx in range(129000, 326000, 4):
        sc = _slot_score(raw, idx)
        if sc == 2:
            _locked_idx = idx
            _human_confirmed = True
            return idx
        if sc == 1 and best_idx < 0:
            best_idx = idx
    if _locked_idx > 0 and _slot_score(raw, _locked_idx) > 0:
        return _locked_idx
    if best_idx > 0:
        _locked_idx = best_idx
        return best_idx
    _locked_idx = -1
    _human_confirmed = False
    return -1

while True:
    if os.path.exists(r"C:\osw_shm\stop.flag"):
        sys.exit(0)
    if not connect_lmu():
        time.sleep(0.5)
        continue
    try:
        raw = ctypes.string_at(ptr, 327680)
        idx = find_player_idx(raw)
        if idx < 0:
            time.sleep(0.2)
            continue

        base = idx - 796
        lap_num, = struct.unpack_from("<i", raw, base + 24)
        vx, vy, vz = struct.unpack_from("<ddd", raw, base + 192)
        speed_kmh = math.sqrt(vx*vx + vy*vy + vz*vz) * 3.6
        gear, = struct.unpack_from("<i", raw, idx - 444)
        rpm, water_t, oil_t, clutch_rpm = struct.unpack_from("<dddd", raw, idx - 440)
        fuel, max_rpm = struct.unpack_from("<dd", raw, idx - 272)
        fuel_cap, = struct.unpack_from("<d", raw, idx - 184)
        flap_act = raw[idx - 179]
        flap_leg = raw[idx - 178]
        rear_bias, = struct.unpack_from("<d", raw, idx - 132)
        bat_frac, = struct.unpack_from("<d", raw, idx - 92)
        boost_tq, = struct.unpack_from("<d", raw, idx - 84)
        auto_calibrate_offsets(raw, idx)
        boost_state = raw[idx - 44]
        tc_val = raw[idx + _off_tc]
        abs_val = raw[idx + _off_abs]
        map_val = raw[idx + _off_map]
        if boost_state == 0 and map_val > 0:
            boost_state = 10 + map_val
        soc_pct, virt_en = struct.unpack_from("<ff", raw, idx - 20)

        yellow_state, = struct.unpack_from("<b", raw, 1761)
        sec_f0, sec_f1, sec_f2 = struct.unpack_from("<bbb", raw, 1762)
        v0 = 2192
        lap_dist, = struct.unpack_from("<d", raw, v0 + 108)
        best_lap, last_lap = struct.unpack_from("<dd", raw, v0 + 148)
        place = raw[v0 + 204]

        wheels = []
        for w_idx, t_off in enumerate((976, 1236, 1496, 1756)):
            press_kpa, = struct.unpack_from("<d", raw, base + t_off - 8)
            t_l, t_c, t_r = struct.unpack_from("<ddd", raw, base + t_off)
            wear, = struct.unpack_from("<d", raw, base + t_off + 24)
            if w_idx in (0, 2):
                t_in, t_mid, t_out = t_r, t_c, t_l
            else:
                t_in, t_mid, t_out = t_l, t_c, t_r
            wheels.extend([
                round(press_kpa * 0.1450377, 1) if 20.0 <= press_kpa <= 400.0 else 0.0,
                round(t_in - 273.15, 1) if 250.0 <= t_in <= 450.0 else 28.0,
                round(t_mid - 273.15, 1) if 250.0 <= t_mid <= 450.0 else 28.0,
                round(t_out - 273.15, 1) if 250.0 <= t_out <= 450.0 else 28.0,
                round(max(0.0, min(100.0, wear * 100.0)), 1) if 0.0 <= wear <= 1.01 else 100.0,
            ])

        u_thr, u_brk, _, u_clt = struct.unpack_from("<dddd", raw, idx - 408)
        f_thr, f_brk, _, f_clt = struct.unpack_from("<dddd", raw, idx - 376)
        f_thr = max(u_thr if -0.05 <= u_thr <= 1.05 else 0.0, f_thr if -0.05 <= f_thr <= 1.05 else 0.0)
        f_brk = max(u_brk if -0.05 <= u_brk <= 1.05 else 0.0, f_brk if -0.05 <= f_brk <= 1.05 else 0.0)
        f_clt = max(u_clt if -0.05 <= u_clt <= 1.05 else 0.0, f_clt if -0.05 <= f_clt <= 1.05 else 0.0)
        thr_pct = round(max(0.0, min(100.0, f_thr * 100.0)), 1) if -0.05 <= f_thr <= 1.05 else 0.0
        brk_pct = round(max(0.0, min(100.0, f_brk * 100.0)), 1) if -0.05 <= f_brk <= 1.05 else 0.0
        clt_pct = round(max(0.0, min(100.0, f_clt * 100.0)), 1) if -0.05 <= f_clt <= 1.05 else 0.0
        b_temps = []
        for t_off in (976, 1236, 1496, 1756):
            bt_k, = struct.unpack_from("<d", raw, base + t_off - 16)
            b_temps.append(round(bt_k - 273.15, 1) if 250.0 <= bt_k <= 1800.0 else 0.0)

        pkt = struct.pack(
            "<idddddddddBBBbbBdddffBBB27f",
            int(gear), float(rpm), float(max_rpm), float(speed_kmh),
            float(water_t), float(fuel), float(fuel_cap), float(rear_bias),
            float(bat_frac), float(boost_tq),
            int(boost_state), int(tc_val), int(abs_val),
            int(yellow_state), int(max(sec_f0, sec_f1, sec_f2)), int(place),
            float(lap_dist), float(best_lap), float(last_lap),
            float(soc_pct), float(virt_en), int(max(1, lap_num + 1)),
            int(flap_act), int(flap_leg),
            *wheels, *b_temps, thr_pct, brk_pct, clt_pct
        )
        sock.sendto(pkt, DEST)
        time.sleep(0.016)
    except Exception:
        ptr = None
        time.sleep(0.5)
