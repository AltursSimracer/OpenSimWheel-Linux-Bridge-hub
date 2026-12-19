import mmap, struct, socket, time, os, sys, math

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
TARGET = ("127.0.0.1", 9005)
shm_phys = shm_gfx = shm_stat = None

def _clean_f(v, default=0.0):
    return float(v) if (isinstance(v, (int, float)) and math.isfinite(v)) else float(default)

while True:
    if os.path.exists(r"C:\osw_shm\stop.flag") or os.path.exists(r"C:\osw_shm\stop_ace.flag"):
        sys.exit(0)
    try:
        if shm_phys is None:
            shm_phys = mmap.mmap(-1, 712, tagname="Local\\acevo_pmf_physics", access=mmap.ACCESS_READ)
        if shm_stat is None:
            shm_stat = mmap.mmap(-1, 712, tagname="Local\\acevo_pmf_static", access=mmap.ACCESS_READ)
        if shm_gfx is None:
            try:
                shm_gfx = mmap.mmap(-1, 1588, tagname="Local\\acevo_pmf_graphics", access=mmap.ACCESS_READ)
            except Exception:
                shm_gfx = None

        shm_phys.seek(0)
        p = shm_phys.read(600)
        pkt_id, gas, brake, fuel, gear, rpms, steer, speed_kmh = struct.unpack_from("<ifffiiff", p, 0)
        p_fl, p_fr, p_rl, p_rr = struct.unpack_from("<ffff", p, 88)
        w_fl, w_fr, w_rl, w_rr = struct.unpack_from("<ffff", p, 120)
        t_fl, t_fr, t_rl, t_rr = struct.unpack_from("<ffff", p, 152)
        tc_val, = struct.unpack_from("<f", p, 204)
        abs_val, = struct.unpack_from("<f", p, 252)
        kers_c, kers_i = struct.unpack_from("<ff", p, 256)
        air_t, road_t = struct.unpack_from("<ff", p, 180)
        bb_val, = struct.unpack_from("<f", p, 564)
        ti_fl, ti_fr, ti_rl, ti_rr = struct.unpack_from("<ffff", p, 368)
        tm_fl, tm_fr, tm_rl, tm_rr = struct.unpack_from("<ffff", p, 384)
        to_fl, to_fr, to_rl, to_rr = struct.unpack_from("<ffff", p, 400)

        if not (-10.0 <= air_t <= 60.0):
            air_t = 22.0
        if not (-10.0 <= road_t <= 80.0):
            road_t = 26.0

        completed_laps = position = i_cur_time = i_last_time = i_best_time = 0
        cur_sector = last_sector_ms = flag_id = 0
        norm_spline = 0.0
        tc_out = int(round(_clean_f(tc_val)))
        abs_out = int(round(_clean_f(abs_val)))

        if shm_gfx is not None:
            try:
                shm_gfx.seek(0)
                g = shm_gfx.read(1400)
                completed_laps, position, i_cur_time, i_last_time, i_best_time = struct.unpack_from("<iiiii", g, 132)
                if not (0 <= completed_laps <= 999):
                    completed_laps = 0
                if not (1 <= position <= 99):
                    position = 1
                if not (0 <= i_cur_time <= 36000000):
                    i_cur_time = 0
                if not (0 <= i_last_time <= 36000000):
                    i_last_time = 0
                if not (0 <= i_best_time <= 36000000):
                    i_best_time = 0
                cur_sector, last_sector_ms = struct.unpack_from("<ii", g, 164)
                norm_spline, = struct.unpack_from("<f", g, 248)
                flag_id, = struct.unpack_from("<i", g, 1328)
                _tc_step, = struct.unpack_from("<i", g, 1372)
                _abs_step, = struct.unpack_from("<i", g, 1384)
                if 0 < _tc_step <= 20:
                    tc_out = _tc_step
                if 0 < _abs_step <= 20:
                    abs_out = _abs_step
            except Exception:
                shm_gfx = None

        shm_stat.seek(0)
        s = shm_stat.read(712)
        max_rpm = 8500
        for off in range(380, 464, 4):
            iv = struct.unpack_from("<i", s, off)[0]
            if 5500 <= iv <= 20000:
                max_rpm = iv
                break
        if max_rpm == 8500:
            max_rpm_f, = struct.unpack_from("<f", s, 204)
            if 6000.0 <= max_rpm_f <= 20000.0:
                max_rpm = int(max_rpm_f)
        if rpms > max_rpm:
            max_rpm = int(rpms)

        msg = struct.pack(
            "<4siififfiiiiiiifffffffffffffffiifi14f",
            b"ACSM",
            int(rpms), int(max_rpm), _clean_f(speed_kmh), int(gear),
            _clean_f(fuel), 60.0,
            int(i_cur_time), int(i_last_time), int(i_best_time),
            int(last_sector_ms) if cur_sector == 1 else 0,
            int(last_sector_ms) if cur_sector == 2 else 0,
            int(completed_laps) + 1, max(1, int(position)), _clean_f(norm_spline),
            _clean_f(t_fl, 25.0), _clean_f(t_fr, 25.0), _clean_f(t_rl, 25.0), _clean_f(t_rr, 25.0),
            _clean_f(air_t, 22.0), _clean_f(road_t, 26.0),
            _clean_f(p_fl), _clean_f(p_fr), _clean_f(p_rl), _clean_f(p_rr),
            _clean_f(w_fl, 100.0), _clean_f(w_fr, 100.0), _clean_f(w_rl, 100.0), _clean_f(w_rr, 100.0),
            tc_out, abs_out,
            (_clean_f(bb_val) if 0.2 <= _clean_f(bb_val) <= 0.9 or 20.0 <= _clean_f(bb_val) <= 90.0 else 0.0), int(flag_id),
            _clean_f(ti_fl, 25.0), _clean_f(tm_fl, 25.0), _clean_f(to_fl, 25.0),
            _clean_f(ti_fr, 25.0), _clean_f(tm_fr, 25.0), _clean_f(to_fr, 25.0),
            _clean_f(ti_rl, 25.0), _clean_f(tm_rl, 25.0), _clean_f(to_rl, 25.0),
            _clean_f(ti_rr, 25.0), _clean_f(tm_rr, 25.0), _clean_f(to_rr, 25.0),
            _clean_f(kers_c, 0.0), _clean_f(kers_i, 0.0),
        )
        sock.sendto(msg, TARGET)
    except Exception:
        shm_phys = shm_gfx = shm_stat = None
        time.sleep(0.2)
    time.sleep(0.008)
