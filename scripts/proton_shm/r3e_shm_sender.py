import mmap, struct, socket, time, os, sys, math

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
TARGET = ("127.0.0.1", 9009)
shm_r3e = None

def _clean_f(v, default=0.0):
    return float(v) if (isinstance(v, (int, float)) and math.isfinite(v)) else float(default)

while True:
    if os.path.exists(r"C:\osw_shm\stop.flag") or os.path.exists(r"C:\osw_shm\stop_r3e.flag"):
        sys.exit(0)
    try:
        if shm_r3e is None:
            for tn in ("Local\\$R3E", "$R3E"):
                try:
                    shm_r3e = mmap.mmap(-1, 4096, tagname=tn, access=mmap.ACCESS_READ)
                    break
                except Exception:
                    pass
            if shm_r3e is None:
                raise RuntimeError("$R3E non pronta")

        shm_r3e.seek(0)
        b = shm_r3e.read(2048)

        gear_r3e, = struct.unpack_from("<i", b, 1408)
        speed_ms, engine_rps, max_engine_rps, upshift_rps = struct.unpack_from("<ffff", b, 1392)
        fuel_left, fuel_cap = struct.unpack_from("<ff", b, 1428)

        rpm = int(round(max(0.0, _clean_f(engine_rps) * 9.5492966)))
        ref_rps = _clean_f(upshift_rps) if _clean_f(upshift_rps) > 100.0 else _clean_f(max_engine_rps)
        max_rpm = int(round(max(4500.0, ref_rps * 9.5492966)))
        if max_rpm < 3000 or max_rpm > 25000:
            max_rpm = 8500
        speed_kmh = max(0.0, _clean_f(speed_ms) * 3.6)

        # convert_ac_gear nel parser: 0=R, 1=N, 2=1a -> gear_r3e + 1
        ac_gear = max(0, min(10, int(gear_r3e) + 1))

        msg = struct.pack(
            "<4siififfiiiiiiifffffffffffffffiifi14f",
            b"ACSM",
            rpm,
            max_rpm,
            speed_kmh,
            ac_gear,
            max(0.0, _clean_f(fuel_left)),
            max(10.0, _clean_f(fuel_cap, 65.0)),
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
        shm_r3e = None
        time.sleep(0.2)
    time.sleep(0.008)
