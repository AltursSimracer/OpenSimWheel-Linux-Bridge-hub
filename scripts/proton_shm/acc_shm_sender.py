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
        bb_val, = struct.unpack_from("<f", p, 276)
        water_temp, = struct.unpack_from("<f", p, 360)

        # Lettura IMO reali da SPageFilePhysics:
        # offset 368: tyreTempI[4] (FL, FR, RL, RR)
        # offset 384: tyreTempM[4] (FL, FR, RL, RR)
        # offset 400: tyreTempO[4] (FL, FR, RL, RR)
        ti_fl, ti_fr, ti_rl, ti_rr = struct.unpack_from("<ffff", p, 368)
        tm_fl, tm_fr, tm_rl, tm_rr = struct.unpack_from("<ffff", p, 384)
        to_fl, to_fr, to_rl, to_rr = struct.unpack_from("<ffff", p, 400)
        b_fl, b_fr, b_rl, b_rr = struct.unpack_from("<ffff", p, 416)

        shm_stat.seek(0)
        s = shm_stat.read(512)
        max_rpm = 8000
        for off in range(380, 440, 4):
            val, mfuel = struct.unpack_from("<if", s, off)
            if 5500 <= val <= 13500 and math.isfinite(mfuel) and 35.0 <= mfuel <= 160.0:
                max_rpm = val
                break

        tc_level = int(round(_clean_f(tc_val, 0.0)))
        abs_level = int(round(_clean_f(abs_val, 0.0)))
        if shm_gfx is not None:
            try:
                shm_gfx.seek(0)
                g = shm_gfx.read(1320)
                g_tc, _, g_abs = struct.unpack_from("<iii", g, 1272)
                if 0 <= g_tc <= 15:
                    tc_level = g_tc
                if 0 <= g_abs <= 15:
                    abs_level = g_abs
            except Exception:
                shm_gfx = None

        msg = struct.pack(
            "<4siiiffffffffffffffiif17f",
            b"ACCS",
            int(rpms), int(max_rpm), int(gear),
            _clean_f(speed_kmh), _clean_f(fuel),
            _clean_f(t_fl, 75.0), _clean_f(t_fr, 75.0),
            _clean_f(t_rl, 75.0), _clean_f(t_rr, 75.0),
            _clean_f(p_fl, 0.0), _clean_f(p_fr, 0.0),
            _clean_f(p_rl, 0.0), _clean_f(p_rr, 0.0),
            _clean_f(w_fl, 100.0), _clean_f(w_fr, 100.0),
            _clean_f(w_rl, 100.0), _clean_f(w_rr, 100.0),
            tc_level,
            abs_level,
            _clean_f(bb_val, 0.0),
            _clean_f(ti_fl, 75.0), _clean_f(tm_fl, 75.0), _clean_f(to_fl, 75.0),
            _clean_f(ti_fr, 75.0), _clean_f(tm_fr, 75.0), _clean_f(to_fr, 75.0),
            _clean_f(ti_rl, 75.0), _clean_f(tm_rl, 75.0), _clean_f(to_rl, 75.0),
            _clean_f(ti_rr, 75.0), _clean_f(tm_rr, 75.0), _clean_f(to_rr, 75.0),
            _clean_f(water_temp, 90.0),
            _clean_f(b_fl, 350.0), _clean_f(b_fr, 350.0), _clean_f(b_rl, 350.0), _clean_f(b_rr, 350.0),
        )
        sock.sendto(msg, TARGET)
    except Exception:
        shm_phys = None
        shm_stat = None
        shm_gfx = None
        time.sleep(0.5)
    time.sleep(0.012)


