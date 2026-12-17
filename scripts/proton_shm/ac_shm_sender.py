import mmap
import struct
import socket
import time
import os
import sys
import math

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
TARGET = ("127.0.0.1", 9001)
shm_phys = None
shm_stat = None
shm_gfx = None


def _clean_f(v, default=0.0):
    return float(v) if (isinstance(v, (int, float)) and math.isfinite(v)) else float(default)


while True:
    if os.path.exists(r"C:\osw_shm\stop.flag"):
        sys.exit(0)
    try:
        if shm_phys is None:
            for tn in ("Local\\acpmf_physics", "acpmf_physics"):
                try:
                    shm_phys = mmap.mmap(-1, 712, tagname=tn, access=mmap.ACCESS_READ)
                    break
                except Exception:
                    pass
            if shm_phys is None:
                raise RuntimeError("acpmf_physics non pronta")
        if shm_stat is None:
            for tn in ("Local\\acpmf_static", "acpmf_static"):
                try:
                    shm_stat = mmap.mmap(-1, 712, tagname=tn, access=mmap.ACCESS_READ)
                    break
                except Exception:
                    pass
            if shm_stat is None:
                raise RuntimeError("acpmf_static non pronta")
        if shm_gfx is None:
            for tn in ("Local\\acpmf_graphics", "acpmf_graphics"):
                try:
                    shm_gfx = mmap.mmap(-1, 1588, tagname=tn, access=mmap.ACCESS_READ)
                    break
                except Exception:
                    pass

        shm_phys.seek(0)
        p = shm_phys.read(512)
        pkt_id, gas, brake, fuel, gear, rpms, steer, speed_kmh = struct.unpack_from("<ifffiiff", p, 0)
        tc_val, = struct.unpack_from("<f", p, 96)
        p_fl, p_fr, p_rl, p_rr = struct.unpack_from("<ffff", p, 100)
        abs_val, = struct.unpack_from("<f", p, 136)
        w_fl, w_fr, w_rl, w_rr = struct.unpack_from("<ffff", p, 148)
        t_fl, t_fr, t_rl, t_rr = struct.unpack_from("<ffff", p, 164)
        air_temp, road_temp = struct.unpack_from("<ff", p, 260)
        bb_val, = struct.unpack_from("<f", p, 276)

        shm_stat.seek(0)
        s = shm_stat.read(512)
        max_rpm = 8500
        max_fuel = 65.0
        for off in range(380, 444, 4):
            val, mfuel = struct.unpack_from("<if", s, off)
            if 4500 <= val <= 20500 and math.isfinite(mfuel) and 15.0 <= mfuel <= 250.0:
                max_rpm = val
                max_fuel = mfuel
                break

        cur_time_ms = last_time_ms = best_time_ms = s1_ms = s2_ms = lap = pos = flag_id = 0
        norm_spline = 0.0
        if shm_gfx is not None:
            try:
                shm_gfx.seek(0)
                g = shm_gfx.read(1400)
                lap, pos = struct.unpack_from("<ii", g, 132)
                cur_time_ms, last_time_ms, best_time_ms, s1_ms = struct.unpack_from("<iiii", g, 140)
                norm_spline, = struct.unpack_from("<f", g, 248)
                flag_id, = struct.unpack_from("<i", g, 1264)
            except Exception:
                shm_gfx = None

        # RawAcPacket ("ACSM", 188 byte): <4siififfiiiiiiifffffffffffffffiifi14f
        msg = struct.pack(
            "<4siififfiiiiiiifffffffffffffffiifi14f",
            b"ACSM",
            int(rpms),
            int(max_rpm),
            _clean_f(speed_kmh),
            int(gear),
            _clean_f(fuel),
            _clean_f(max_fuel, 65.0),
            int(cur_time_ms),
            int(last_time_ms),
            int(best_time_ms),
            int(s1_ms),
            int(s2_ms),
            int(lap),
            int(pos),
            _clean_f(norm_spline),
            _clean_f(t_fl, 75.0), _clean_f(t_fr, 75.0), _clean_f(t_rl, 75.0), _clean_f(t_rr, 75.0),
            _clean_f(air_temp, 22.0), _clean_f(road_temp, 26.0),
            _clean_f(p_fl, 26.0), _clean_f(p_fr, 26.0), _clean_f(p_rl, 26.0), _clean_f(p_rr, 26.0),
            _clean_f(w_fl, 100.0), _clean_f(w_fr, 100.0), _clean_f(w_rl, 100.0), _clean_f(w_rr, 100.0),
            int(round(_clean_f(tc_val, 0.0))),
            int(round(_clean_f(abs_val, 0.0))),
            _clean_f(bb_val, 0.55),
            int(flag_id),
            *([0.0] * 14),
        )
        sock.sendto(msg, TARGET)
    except Exception:
        shm_phys = None
        shm_stat = None
        shm_gfx = None
        time.sleep(0.5)
    time.sleep(0.012)
