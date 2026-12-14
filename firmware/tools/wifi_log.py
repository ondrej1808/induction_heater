"""Log all heater data over Wi-Fi SCPI (MEAS:ALL + MEAS:PROBe, ~10 Hz) to CSV and grab Siglent scope screenshots
on every state change and every 10 s.

Usage: python tools/wifi_log.py <out_dir> <seconds>
Returns: nothing; writes log.csv and scope_<t>_<state>.bmp into out_dir.
"""
import os, socket, sys, threading, time
import vxi11

OUT, DUR = sys.argv[1], float(sys.argv[2])
lock = threading.Lock()


def shot(name):
    """Save one scope screenshot. Params: name file stem. Returns: None (errors printed)."""
    if not lock.acquire(blocking=False):
        return
    try:
        sc = vxi11.Instrument("192.168.1.24"); sc.timeout = 15
        sc.write("SCDP"); open(os.path.join(OUT, name + ".bmp"), "wb").write(sc.read_raw()); sc.close()
    except Exception as e:
        print("scope err", e, flush=True)
    finally:
        lock.release()


def ask(f, s, cmd, ok=lambda r: True):
    """Query heater, skipping prompt lines and stale replies that fail ok(). Params: f reader, s socket,
    cmd, ok predicate on the reply. Returns: reply str ('' after 4 rejected lines)."""
    s.sendall((cmd + "\n").encode())
    for _ in range(4):
        r = f.readline().strip().lstrip("> ").strip()
        if r and ok(r):
            return r
    return ""


s = socket.create_connection(("192.168.1.25", 5025), 3); s.settimeout(3)
f = s.makefile("r")
time.sleep(0.5)
s.settimeout(0.3)
try:
    while s.recv(4096):
        pass
except Exception:
    pass
s.settimeout(3)
os.makedirs(OUT, exist_ok=True)
log = open(os.path.join(OUT, "log.csv"), "w")
log.write("t_s,state,f_hz,duty_pct,theta_deg,phi_raw_deg,samples,cap_events,probe_th1,probe_th2,probe_dth,load,power_pct,fault\n")
t0 = time.time(); last_state = None; last_shot = -99
while time.time() - t0 < DUR:
    t = time.time() - t0
    try:
        a = ask(f, s, "MEAS:ALL?", lambda r: r.count(",") == 6).split(",")
        if len(a) != 7:
            continue
        pr = ask(f, s, "MEAS:PROB?", lambda r: r.count(",") == 4) or ",,,,"
        flt = ask(f, s, "MEAS:FAUL?", lambda r: r.startswith('"')) if a[0] == "FAULT" else ""
    except Exception as e:
        print("err", e, flush=True); time.sleep(1); continue
    log.write(f"{t:.2f},{','.join(a)},{pr},{flt}\n"); log.flush()
    if a[0] != last_state:
        print(f"{t:7.2f}s {a[0]:<6} f={a[1]} theta={a[3]} phi={a[4]} n={a[5]} probe={pr} {flt}", flush=True)
        threading.Thread(target=shot, args=(f"scope_{t:06.1f}_{a[0]}",)).start(); last_shot = t
        last_state = a[0]
    elif t - last_shot > 10:
        threading.Thread(target=shot, args=(f"scope_{t:06.1f}_{a[0]}",)).start(); last_shot = t
    time.sleep(0.08)
s.close()
