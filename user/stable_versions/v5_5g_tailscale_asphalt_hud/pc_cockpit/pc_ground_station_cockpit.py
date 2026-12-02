"""
================================================================================
CYBERROVER X5 — VERSION 4.4: ZERO-LATENCY DIRECT-PATH PC COCKPIT
================================================================================
Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
Target Platform: Windows 10 / 11 Laptop or PC (Python 3, Zero Extra Installs)

V4.4 DIRECT-PATH ZERO-LATENCY ARCHITECTURE:
  1. Dedicated 200 Hz + Instant-Change Control Thread (ZERO HUD/print blocking,
     ZERO XInputSetState rumble USB/2.4GHz stalls, ZERO keyboard release latch).
  2. 921600 Baud Direct USB Serial (8x faster than 115200) -> 0ms ESP-NOW TX.
  3. Isolated Background RX Telemetry & HUD Threads (thread-safe telemetry & RTT).
  4. Precision Differential Steering (5% Deadzone):
     - Forward/Reverse + Steer X%: Outer wheel keeps 100% throttle, Inner wheel
       slows by exact X% (e.g., 10% Left -> Left wheel slows 10% while held).
     - Throttle: RT/LT Triggers OR Left Stick Y (LY) | Steer: RX ONLY (LX/RY OFF).
================================================================================
"""

import sys
import time
import os
import json
import socket
import ctypes
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("\n[ERROR] 'pyserial' library not found! Run: pip install pyserial\n")
    sys.exit(1)

if os.name != 'nt':
    print("\n[ERROR] Windows required for ctypes key polling & XInput.")
    sys.exit(1)

user32 = ctypes.windll.user32
user32.GetAsyncKeyState.restype = ctypes.c_short

try:
    winmm = ctypes.windll.winmm
    winmm.timeBeginPeriod(1)
except Exception:
    winmm = None

# Boost Windows process priority slightly for sub-millisecond timing stability
try:
    kernel32 = ctypes.windll.kernel32
    ABOVE_NORMAL_PRIORITY_CLASS = 0x00008000
    kernel32.SetPriorityClass(kernel32.GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS)
except Exception:
    pass

# ==============================================================================
# NATIVE WINDOWS XINPUT ENGINE (PURE FAST INPUT READ — ZERO RUMBLE STALLS)
# ==============================================================================
class XINPUT_GAMEPAD(ctypes.Structure):
    _fields_ = [
        ("wButtons",      ctypes.c_ushort),
        ("bLeftTrigger",  ctypes.c_ubyte),
        ("bRightTrigger", ctypes.c_ubyte),
        ("sThumbLX",      ctypes.c_short),
        ("sThumbLY",      ctypes.c_short),
        ("sThumbRX",      ctypes.c_short),
        ("sThumbRY",      ctypes.c_short),
    ]

class XINPUT_STATE(ctypes.Structure):
    _fields_ = [
        ("dwPacketNumber", ctypes.c_ulong),
        ("Gamepad",        XINPUT_GAMEPAD),
    ]

xinput_dll = None
for dll_name in ("xinput1_4", "xinput9_1_0", "xinput1_3"):
    try:
        xinput_dll = getattr(ctypes.windll, dll_name)
        xinput_dll.XInputGetState.argtypes = [ctypes.c_uint, ctypes.POINTER(XINPUT_STATE)]
        xinput_dll.XInputGetState.restype  = ctypes.c_uint
        break
    except Exception:
        xinput_dll = None

# XInput Button Bitmasks
XINPUT_DPAD_UP    = 0x0001
XINPUT_DPAD_DOWN  = 0x0002
XINPUT_DPAD_LEFT  = 0x0004
XINPUT_DPAD_RIGHT = 0x0008
XINPUT_START      = 0x0010
XINPUT_BACK       = 0x0020
XINPUT_LB         = 0x0100
XINPUT_RB         = 0x0200
XINPUT_A          = 0x1000
XINPUT_B          = 0x2000
XINPUT_X          = 0x4000
XINPUT_Y          = 0x8000

STICK_DEADZONE   = 0.05   # Exact 5% stick deadzone
TRIGGER_DEADZONE = 13     # ~5% trigger deadzone (13 / 255)

def normalize_axis(raw_val, deadzone=STICK_DEADZONE):
    norm = max(-1.0, min(1.0, raw_val / 32767.0))
    if abs(norm) <= deadzone:
        return 0.0
    return norm

def normalize_trigger(raw_val, deadzone=TRIGGER_DEADZONE):
    if raw_val <= deadzone:
        return 0.0
    return min(1.0, raw_val / 255.0)

def scale_to_motor_pwm(mag, max_pwm):
    if mag <= 0.01:
        return 0
    min_run = min(48, max_pwm)
    return int(round(min_run + mag * (max_pwm - min_run)))

# Virtual Key Codes
VK_SPACE  = 0x20
VK_ESCAPE = 0x1B
VK_0      = 0x30
VK_A      = 0x41
VK_C      = 0x43
VK_D      = 0x44
VK_E      = 0x45
VK_H      = 0x48
VK_K      = 0x4B
VK_L      = 0x4C
VK_P      = 0x50
VK_Q      = 0x51
VK_R      = 0x52
VK_S      = 0x53
VK_W      = 0x57
VK_Z      = 0x5A

def is_key_down(vk_code):
    return bool(user32.GetAsyncKeyState(vk_code) & 0x8000)

# Command & Mode Tables
CMD_STOP        = 0
CMD_FORWARD     = 1
CMD_BACKWARD    = 2
CMD_PIVOT_LEFT  = 3
CMD_PIVOT_RIGHT = 4
CMD_LEFT_FRONT  = 5
CMD_RIGHT_FRONT = 6
CMD_LEFT_BACK   = 7
CMD_RIGHT_BACK  = 8
CMD_ANALOG      = 9

CMD_DISPLAY_MAP = {
    CMD_STOP:        ('■ STOPPED     ', 'Dead-Man Active'),
    CMD_FORWARD:     ('▲ FORWARD     ', '[W] Straight'),
    CMD_BACKWARD:    ('▼ REVERSE     ', '[S] Backing Up'),
    CMD_PIVOT_LEFT:  ('↺ PIVOT LEFT  ', '[A] Spin CCW'),
    CMD_PIVOT_RIGHT: ('↻ PIVOT RIGHT ', '[D] Spin CW'),
    CMD_LEFT_FRONT:  ('↖ FRONT LEFT  ', '[W+A / Q]'),
    CMD_RIGHT_FRONT: ('↗ FRONT RIGHT ', '[W+D / E]'),
    CMD_LEFT_BACK:   ('↙ BACK LEFT   ', '[S+A / Z]'),
    CMD_RIGHT_BACK:  ('↘ BACK RIGHT  ', '[S+D / C]'),
    CMD_ANALOG:      ('◈ ARES DIRECT ', 'Direct Proportional')
}

LIGHT_MODES = ["OFF", "LOW BEAM (35%)", "HIGH BEAM (100%)", "FAST STROBE", "POLICE FLASH", "BREATH PULSE"]
HORN_TYPES  = ["DEFAULT HORN", "POLICE SIREN", "HI-LO SIREN", "TRIPLE CHIRP", "SHOW MELODY"]

GEARS = {
    1: {'pwm': 70,  'speed_kmh': 3.11, 'desc': 'Crawl'},
    2: {'pwm': 90,  'speed_kmh': 4.00, 'desc': 'Creep'},
    3: {'pwm': 115, 'speed_kmh': 5.11, 'desc': 'Patrol'},
    4: {'pwm': 140, 'speed_kmh': 6.22, 'desc': 'City'},
    5: {'pwm': 165, 'speed_kmh': 7.33, 'desc': 'Cruise'},
    6: {'pwm': 190, 'speed_kmh': 8.44, 'desc': 'Transit'},
    7: {'pwm': 215, 'speed_kmh': 9.55, 'desc': 'Fast'},
    8: {'pwm': 235, 'speed_kmh': 10.44, 'desc': 'Sport'},
    9: {'pwm': 255, 'speed_kmh': 11.31, 'desc': 'Max Sprint'}
}

SERIAL_BAUD      = 921600
TX_HEARTBEAT_SEC = 0.005   # 200 Hz base keepalive rate (USB Serial)
TX_MIN_GAP_SEC   = 0.002   # Instant transmit on any input change (max 500 Hz burst)
UDP_5G_PORT      = 5005
DEFAULT_5G_IP    = "100.99.35.120"
WEB_HUD_PORT     = 8050    # Local Unified VDO.Ninja + Telemetry Web HUD port


class SerialTransport:
    def __init__(self, port_name):
        self.port_name = port_name
        self.ser = serial.Serial(port_name, SERIAL_BAUD, timeout=0, write_timeout=0)
        time.sleep(0.6)
        self.ser.reset_input_buffer()
        self.ser.reset_output_buffer()
        self.is_5g = False
        self.link_title = "ESP-NOW Ch 1"
        self.label = f"{port_name} @ {SERIAL_BAUD}"
        self.tx_heartbeat = TX_HEARTBEAT_SEC
        self.tx_min_gap = TX_MIN_GAP_SEC
        self.max_rtt_ms = 400.0

    def write(self, frame):
        self.ser.write(frame)

    def read_chunk(self):
        n = self.ser.in_waiting
        if n > 0:
            return self.ser.read(n).decode('utf-8', errors='ignore')
        return None

    def close(self):
        self.ser.close()


class Udp5gTransport:
    def __init__(self, target_ip, port=UDP_5G_PORT):
        self.target = (target_ip, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("0.0.0.0", 0))
        self.sock.setblocking(False)
        self.is_5g = True
        self.link_title = "5G TAILSCALE UDP"
        self.label = f"5G UDP -> {target_ip}:{port}"
        self.tx_heartbeat = 0.015   # ~66 Hz steady 5G cellular control
        self.tx_min_gap = 0.004     # Instant change burst cap
        self.max_rtt_ms = 1500.0

    def write(self, frame):
        self.sock.sendto(frame, self.target)

    def read_chunk(self):
        chunks = []
        while True:
            try:
                data, _ = self.sock.recvfrom(1024)
                if data:
                    chunks.append(data.decode('utf-8', errors='ignore'))
            except BlockingIOError:
                break
        return "".join(chunks) if chunks else None

    def close(self):
        self.sock.close()


def load_saved_5g_ip():
    cfg_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tailscale_target.txt")
    try:
        with open(cfg_path, "r", encoding="utf-8") as f:
            val = f.read().strip()
            if val:
                return val
    except Exception:
        pass
    return DEFAULT_5G_IP


def save_5g_ip(ip_str):
    cfg_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tailscale_target.txt")
    try:
        with open(cfg_path, "w", encoding="utf-8") as f:
            f.write(ip_str.strip() + "\n")
    except Exception:
        pass


def get_local_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"

def find_serial_ports():
    return [p.device for p in serial.tools.list_ports.comports()]

def main():
    os.system('cls')
    print("=" * 78)
    print("  CYBERROVER X5 — V4.4 ZERO-LATENCY DIRECT COCKPIT (921600 BAUD + 5% DZ) ")
    print("=" * 78)

    ports = find_serial_ports()
    print("\nSelect Control Transport Mode:")
    if ports:
        print(f"  [1] Local ESP-NOW USB Dongle ({', '.join(ports)})")
    else:
        print("  [1] Local ESP-NOW USB Dongle (No COM port detected)")
    saved_ip = load_saved_5g_ip()
    print(f"  [2] 5G Internet via Tailscale UDP (Phone IP: {saved_ip}:{UDP_5G_PORT})")

    default_mode = "1" if ports else "2"
    mode_sel = input(f"\nChoose Mode [1/2] (Enter = {default_mode}): ").strip() or default_mode

    transport = None
    if mode_sel == "2":
        ip_in = input(f"Enter Rover Phone Tailscale IP (Enter = {saved_ip}): ").strip() or saved_ip
        save_5g_ip(ip_in)
        try:
            transport = Udp5gTransport(ip_in, UDP_5G_PORT)
        except Exception as e:
            print(f"\n[ERROR] Could not open 5G UDP socket: {e}")
            if winmm: winmm.timeEndPeriod(1)
            try: input("Press ENTER to exit...")
            except Exception: pass
            sys.exit(1)
    else:
        if not ports:
            print("\n[!] No USB Serial COM ports found! Plug in your 38-pin ESP32 Dongle or select [2] 5G Mode.\n")
            try: input("Press ENTER to exit...")
            except Exception: pass
            if winmm: winmm.timeEndPeriod(1)
            sys.exit(1)

        choice = 0
        if len(ports) == 1:
            print(f"\n>>> Auto-selected connected port: {ports[0]}")
        else:
            print("\nDetected USB Serial Ports:")
            for idx, p in enumerate(ports):
                print(f"  [{idx + 1}] {p}")
            try:
                sel = int(input(f"\nSelect Port [1-{len(ports)}]: ")) - 1
                choice = max(0, min(sel, len(ports) - 1))
            except ValueError:
                choice = 0

        port_name = ports[choice]
        try:
            transport = SerialTransport(port_name)
        except Exception as e:
            print(f"\n[ERROR] Could not open {port_name}: {e}")
            print("Close Arduino IDE Serial Monitor if it is holding the port open!")
            if winmm: winmm.timeEndPeriod(1)
            try: input("Press ENTER to exit...")
            except Exception: pass
            sys.exit(1)

    # Shared State Snapshot (lockless GIL reads for background RX/HUD threads)
    seq_send_ts = [0.0] * 256
    state = {
        "current_gear": 5,
        "light_mode": 0,
        "horn_type": 0,
        "active_horn_id": 0,
        "police_pursuit": False,
        "rev_beep_en": True,
        "active_cmd_id": CMD_STOP,
        "active_source": "IDLE",
        "turbo_active": False,
        "horn_active": False,
        "ares_connected": False,
        "ares_slot": 0,
        "ares_left_cmd_pwm": 0,
        "ares_right_cmd_pwm": 0,
        "total_sent": 0,
        "link_status": "SEARCHING",
        "total_acks": 0,
        "rover_battery": "0.00V",
        "telemetry_l_pwm": 0,
        "telemetry_r_pwm": 0,
        "telemetry_l_current": 0.0,
        "telemetry_r_current": 0.0,
        "rover_flags": 0,
        "last_ack_time": 0.0,
        "online_sec": 0.0,
        "moving_sec": 0.0,
        "rtt_avg_ms": 0.0,
        "rtt_min_ms": 999.0,
        "rtt_max_ms": 0.0,
    }

    stop_event = threading.Event()
    usb_disconnected = threading.Event()

    # --- Thread 1: Isolated RX Telemetry & True RTT Reader ---
    def rx_worker():
        rx_buffer = ""
        while not stop_event.is_set():
            try:
                raw_data = transport.read_chunk()
                if raw_data:
                    now_p = time.perf_counter()
                    rx_buffer += raw_data
                    while '\n' in rx_buffer:
                        line, rx_buffer = rx_buffer.split('\n', 1)
                        line = line.strip()
                        if line.startswith("STAT:"):
                            for p in line[5:].split(','):
                                if p == "ACK_OK":
                                    state["link_status"] = "ACK_OK"
                                    state["last_ack_time"] = now_p
                                elif p == "NO_ACK":
                                    if now_p - state["last_ack_time"] > 0.6:
                                        state["link_status"] = "NO_ACK"
                                        state["rover_battery"] = "0.00V"
                                        state["telemetry_l_pwm"] = 0
                                        state["telemetry_r_pwm"] = 0
                                        state["telemetry_l_current"] = 0.0
                                        state["telemetry_r_current"] = 0.0
                                        state["rover_flags"] = 0
                                        state["rtt_avg_ms"] = 0.0
                                elif p.startswith("SEQ:"):
                                    try:
                                        echo_seq = int(p[4:]) & 0xFF
                                        sent_t = seq_send_ts[echo_seq]
                                        if sent_t > 0.0:
                                            rtt_sample = (now_p - sent_t) * 1000.0
                                            if 0.1 <= rtt_sample <= transport.max_rtt_ms:
                                                prev = state["rtt_avg_ms"]
                                                state["rtt_avg_ms"] = rtt_sample if prev == 0.0 else (prev * 0.85 + rtt_sample * 0.15)
                                                if rtt_sample < state["rtt_min_ms"]:
                                                    state["rtt_min_ms"] = rtt_sample
                                                if rtt_sample > state["rtt_max_ms"]:
                                                    state["rtt_max_ms"] = rtt_sample
                                            seq_send_ts[echo_seq] = 0.0
                                    except Exception:
                                        pass
                                elif p.startswith("BAT:"):
                                    state["rover_battery"] = p[4:]
                                elif p.startswith("ACKS:"):
                                    try: state["total_acks"] = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("ML:"):
                                    try: state["telemetry_l_pwm"] = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("MR:"):
                                    try: state["telemetry_r_pwm"] = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("IL:"):
                                    try:
                                        val = p[3:]
                                        if val.endswith('A'): val = val[:-1]
                                        state["telemetry_l_current"] = float(val)
                                    except Exception: pass
                                elif p.startswith("IR:"):
                                    try:
                                        val = p[3:]
                                        if val.endswith('A'): val = val[:-1]
                                        state["telemetry_r_current"] = float(val)
                                    except Exception: pass
                                elif p.startswith("RF:"):
                                    try: state["rover_flags"] = int(p[3:])
                                    except Exception: pass
                else:
                    if transport.is_5g and state["last_ack_time"] > 0.0 and (time.perf_counter() - state["last_ack_time"] > 0.9):
                        state["link_status"] = "NO_ACK"
                        state["rover_battery"] = "0.00V"
                        state["telemetry_l_pwm"] = 0
                        state["telemetry_r_pwm"] = 0
                        state["telemetry_l_current"] = 0.0
                        state["telemetry_r_current"] = 0.0
                        state["rover_flags"] = 0
                        state["rtt_avg_ms"] = 0.0
                    time.sleep(0.002)
            except (serial.SerialException, OSError) as exc:
                if not transport.is_5g:
                    usb_disconnected.set()
                    stop_event.set()
                    break
                time.sleep(0.01)
            except Exception:
                time.sleep(0.005)

    def build_hud_snapshot():
        g = state["current_gear"]
        gear_info = GEARS[g]
        cmd_id = state["active_cmd_id"]
        is_online = (state["link_status"] == "ACK_OK" and state["total_acks"] > 0)

        if not is_online:
            actual_kmh = 0.0
            rtt_avg = 0.0
            rtt_min = 0.0
            rtt_max = 0.0
            tl = 0.0
            tr = 0.0
            bat_str = "0.00V"
            bat_v = 0.0
            l_pwm = 0
            r_pwm = 0
            flags = 0
        else:
            if cmd_id == CMD_ANALOG:
                peak_pwm = max(abs(state["ares_left_cmd_pwm"]), abs(state["ares_right_cmd_pwm"]))
                actual_kmh = (peak_pwm / 255.0) * 11.31
            else:
                actual_kmh = 11.31 if state["turbo_active"] else (0.00 if cmd_id == CMD_STOP else gear_info['speed_kmh'])
            rtt_avg = state["rtt_avg_ms"]
            rtt_min = state["rtt_min_ms"] if state["rtt_min_ms"] < 900.0 else 0.0
            rtt_max = state["rtt_max_ms"]
            tl = state["telemetry_l_current"]
            tr = state["telemetry_r_current"]
            bat_str = state["rover_battery"]
            try:
                bat_v = float(bat_str.rstrip("Vv "))
            except Exception:
                bat_v = 0.0
            l_pwm = state["telemetry_l_pwm"]
            r_pwm = state["telemetry_r_pwm"]
            flags = state["rover_flags"]

        return {
            "gear": g,
            "gear_desc": gear_info["desc"],
            "gear_pwm": gear_info["pwm"],
            "speed_kmh": round(actual_kmh, 2),
            "cmd_id": cmd_id,
            "online": is_online,
            "link_label": transport.link_title,
            "rtt_avg": round(rtt_avg, 1),
            "rtt_min": round(rtt_min, 1),
            "rtt_max": round(rtt_max, 1),
            "online_sec": round(state["online_sec"], 1),
            "moving_sec": round(state["moving_sec"], 1),
            "ares": state["ares_connected"],
            "ares_slot": state["ares_slot"],
            "source": state["active_source"],
            "battery": bat_str,
            "battery_v": bat_v,
            "il": round(tl, 2),
            "ir": round(tr, 2),
            "total_a": round(tl + tr, 2),
            "l_pwm": l_pwm,
            "r_pwm": r_pwm,
            "cmd_l": state["ares_left_cmd_pwm"] if is_online else 0,
            "cmd_r": state["ares_right_cmd_pwm"] if is_online else 0,
            "turbo": state["turbo_active"] if is_online else False,
            "light_mode": state["light_mode"],
            "light_label": LIGHT_MODES[state["light_mode"]],
            "horn_type": state["active_horn_id"],
            "horn_label": HORN_TYPES[state["active_horn_id"]],
            "horn_active": state["horn_active"] or state["police_pursuit"],
            "police": state["police_pursuit"],
            "rev_beep": state["rev_beep_en"],
            "flags": flags,
            "sent": state["total_sent"],
            "acks": state["total_acks"],
        }

    # --- Thread 2: Unified Web HUD HTTP + 30 Hz SSE Server ---
    html_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cockpit_hud.html")
    web_url = None
    lan_url = None
    web_server = None

    class CockpitWebHandler(BaseHTTPRequestHandler):
        def log_message(self, format, *args):
            return

        def do_GET(self):
            if self.path == "/" or self.path.startswith("/?"):
                try:
                    with open(html_path, "rb") as f:
                        body = f.read()
                    self.send_response(200)
                    self.send_header("Content-Type", "text/html; charset=utf-8")
                    self.send_header("Cache-Control", "no-store")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                except Exception as exc:
                    self.send_error(500, f"HUD load error: {exc}")
            elif self.path == "/api/ping":
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(b'{"ok":true}')
            elif self.path == "/events":
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-cache")
                self.send_header("Connection", "keep-alive")
                self.end_headers()
                try:
                    while not stop_event.is_set():
                        payload = json.dumps(build_hud_snapshot(), separators=(",", ":"))
                        self.wfile.write(f"data: {payload}\n\n".encode("utf-8"))
                        self.wfile.flush()
                        time.sleep(0.033)
                    self.wfile.write(b"event: disconnected\ndata: {}\n\n")
                    self.wfile.flush()
                except Exception:
                    pass
            else:
                self.send_error(404)

        def do_POST(self):
            if self.path == "/api/action":
                try:
                    length = int(self.headers.get("Content-Length", "0"))
                    raw = self.rfile.read(min(length, 1024)).decode("utf-8", errors="ignore")
                    act = json.loads(raw).get("action", "")
                    if act == "gear_up":
                        state["current_gear"] = min(9, state["current_gear"] + 1)
                    elif act == "gear_down":
                        state["current_gear"] = max(1, state["current_gear"] - 1)
                    elif act == "cycle_light":
                        state["police_pursuit"] = False
                        state["light_mode"] = (state["light_mode"] + 1) % len(LIGHT_MODES)
                    elif act == "cycle_horn":
                        state["horn_type"] = (state["horn_type"] + 1) % len(HORN_TYPES)
                    elif act == "toggle_police":
                        state["police_pursuit"] = not state["police_pursuit"]
                    elif act == "toggle_rev_beep":
                        state["rev_beep_en"] = not state["rev_beep_en"]
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(b'{"ok":true}')
                except Exception:
                    self.send_error(400)
            else:
                self.send_error(404)

    class ReusableThreadingHTTPServer(ThreadingHTTPServer):
        allow_reuse_address = True

    if os.path.exists(html_path):
        for try_port in range(WEB_HUD_PORT, WEB_HUD_PORT + 6):
            try:
                web_server = ReusableThreadingHTTPServer(("0.0.0.0", try_port), CockpitWebHandler)
                web_url = f"http://127.0.0.1:{try_port}"
                lan_url = f"http://{get_local_ip()}:{try_port}"
                web_thread = threading.Thread(target=web_server.serve_forever, daemon=True)
                web_thread.start()
                threading.Timer(0.35, lambda u=web_url: webbrowser.open(u)).start()
                break
            except OSError:
                web_server = None

    # --- Thread 3: Isolated Single-Flush ANSI HUD Renderer (~12 Hz) ---
    def hud_worker():
        while not stop_event.is_set():
            snap = build_hud_snapshot()
            g = snap["gear"]
            gear_info = GEARS[g]
            cmd_id = snap["cmd_id"]
            actual_kmh = snap["speed_kmh"]

            cmd_display, cmd_sub = CMD_DISPLAY_MAP.get(cmd_id, ('IDLE', ''))
            is_online = snap["online"]
            rtt_avg = snap["rtt_avg"]
            rtt_min = snap["rtt_min"]
            rtt_max = snap["rtt_max"]
            link_str = f"ONLINE ({rtt_avg:4.1f} ms RTT)" if is_online else "SEARCHING / NO ACK"
            lat_str  = f"RTT Avg:{rtt_avg:4.1f}ms  Min:{rtt_min:4.1f}ms  Max:{rtt_max:4.1f}ms  (Direct Path)"
            ares_str = f"CONNECTED [Slot {snap['ares_slot']} | 5% DZ | Proportional Inner Turn]" if snap["ares"] else "DISCONNECTED (Keyboard Mode)"

            tl = snap["il"]
            tr = snap["ir"]
            total_current = snap["total_a"]
            filled_bars = int(min(20, max(0, (total_current / 15.0) * 20)))
            load_bar = "█" * filled_bars + "░" * (20 - filled_bars)

            lgt_str = "POLICE PURSUIT!" if snap["police"] else snap["light_label"]
            hrn_str = snap["horn_label"] + (" [ON]" if snap["horn_active"] else "")
            rb_str  = "ON" if snap["rev_beep"] else "OFF"
            hl_warn = ""
            if snap["flags"] & 0x01:
                hl_warn += " [HIGH LOAD!]"
            if snap["flags"] & 0x02:
                hl_warn += " [LOW BAT!]"
            if snap["flags"] & 0x04:
                hl_warn += " [BROWNOUT REBOOT!]"

            web_line = f"  WEB FPV HUD   : {web_url}  (Phone/LAN: {lan_url})" if web_url else "  WEB FPV HUD   : OFF (cockpit_hud.html missing)"

            buf = (
                "\033[H"
                + "=" * 78 + "\033[K\n"
                + "  CYBERROVER X5 — V4.4 ZERO-LATENCY DIRECT COCKPIT (921600 BAUD | 200+ Hz)\033[K\n"
                + "=" * 78 + "\033[K\n"
                + f"  RADIO LINK    : {transport.link_title:<27} STATUS : {link_str:<23}\033[K\n"
                + f"  END-TO-END LAG: {lat_str:<60}\033[K\n"
                + f"  ARES GAMEPAD  : {ares_str:<60}\033[K\n"
                + f"  ROVER BATTERY : {snap['battery']:<18}          TOTAL CURRENT: {total_current:5.2f} A{hl_warn}\033[K\n"
                + f"  CURRENT LOAD  : [{load_bar}] {total_current:4.1f}A / 15.0A MAX\033[K\n"
                + f"  MOTORS        : L: {snap['l_pwm']:+4d} PWM ({tl:4.2f} A)  |  R: {snap['r_pwm']:+4d} PWM ({tr:4.2f} A)\033[K\n"
                + "-" * 78 + "\033[K\n"
                + f"  GEAR / SPEED  : [{g}/9] {gear_info['desc']:<10} (Max {gear_info['pwm']:3d}) | EST: {actual_kmh:5.2f} km/h | TURBO: {'ON!' if snap['turbo'] else 'OFF'}\033[K\n"
                + f"  LIGHTS & AUDIO: LED: {lgt_str:<16} | HORN: {hrn_str:<19} | REV-BEEP: {rb_str}\033[K\n"
                + f"  DRIVE STATE   : {cmd_display:<15} [{snap['source']:<8}] L:{snap['cmd_l']:+4d} R:{snap['cmd_r']:+4d}\033[K\n"
                + "-" * 78 + "\033[K\n"
                + "  ARES    : [RT/LT or LY] Throttle | [RX] Steer 5% DZ (10% turn = 10% inner) \033[K\n"
                + "            [A] Turbo | [B] Brake | [LB/RB] Gear | [X/X+DPad] | [Y/Y+DPad]    \033[K\n"
                + "            [Start] RevBeep | [Back] Police Pursuit                           \033[K\n"
                + "  KEYBD   : [WASD]+[Q/E/Z/C] Drive | [1-9] Gear | [SPACE] Turbo | [ESC] Exit  \033[K\n"
                + "            [L] Lights | [H] Horn | [K] Siren | [P] Police | [R] RevBeep      \033[K\n"
                + "=" * 78 + "\033[K\n"
                + f"{web_line:<78}\033[K\n"
                + f"  Link: {transport.label} | Sent: {snap['sent']} | ACKs: {snap['acks']}   \033[K\n"
            )
            try:
                sys.stdout.write(buf)
                sys.stdout.flush()
            except Exception:
                pass
            time.sleep(0.08)

    os.system('cls')
    print("\n" * 22)

    rx_thread = threading.Thread(target=rx_worker, daemon=True)
    hud_thread = threading.Thread(target=hud_worker, daemon=True)
    rx_thread.start()
    hud_thread.start()

    def cleanup_and_exit(msg, send_stop=False):
        stop_event.set()
        if send_stop:
            try:
                transport.write(bytes([0xAA, CMD_STOP, 0, state["current_gear"], 0, 0, pc_seq, 0x55]))
            except Exception:
                pass
        time.sleep(0.08)
        try:
            transport.close()
        except Exception:
            pass
        if web_server is not None:
            try:
                web_server.shutdown()
                web_server.server_close()
            except Exception:
                pass
        if winmm:
            winmm.timeEndPeriod(1)
        print(msg)

    # Main Direct-Path Control Loop State
    pc_seq = 0
    last_serial_tx = 0.0
    last_payload = None
    ares_connected = False
    ares_slot = 0
    last_ares_scan = 0.0
    prev_lb = prev_rb = prev_y = prev_du = prev_dd = prev_dl = prev_dr = prev_start = prev_back = False
    y_combo_used = False
    prev_l_key = prev_k_key = prev_p_key = prev_r_key = False
    x_state = XINPUT_STATE()
    last_loop_t = time.perf_counter()

    try:
        while True:
            perf_now = time.perf_counter()
            dt_loop = min(0.25, max(0.0, perf_now - last_loop_t))
            last_loop_t = perf_now
            if state["link_status"] == "ACK_OK" and state["total_acks"] > 0:
                state["online_sec"] += dt_loop
                if (abs(state["telemetry_l_pwm"]) > 10 or abs(state["telemetry_r_pwm"]) > 10
                        or state["active_cmd_id"] != CMD_STOP):
                    state["moving_sec"] += dt_loop

            if usb_disconnected.is_set() or stop_event.is_set():
                cleanup_and_exit(f"\n\n>>> [DISCONNECTED] {transport.label} closed. Exiting cockpit...")
                return

            if is_key_down(VK_ESCAPE):
                cleanup_and_exit("\n\n>>> ESC Pressed. Exiting safely...", send_stop=True)
                return

            # 1. Keyboard Gears & Single-Tap Function Toggles
            for g in range(1, 10):
                if is_key_down(VK_0 + g):
                    state["current_gear"] = g
                    break

            l_now = is_key_down(VK_L)
            if l_now and not prev_l_key:
                state["police_pursuit"] = False
                state["light_mode"] = (state["light_mode"] + 1) % len(LIGHT_MODES)
            prev_l_key = l_now

            k_now = is_key_down(VK_K)
            if k_now and not prev_k_key:
                state["horn_type"] = (state["horn_type"] + 1) % len(HORN_TYPES)
            prev_k_key = k_now

            p_now = is_key_down(VK_P)
            if p_now and not prev_p_key:
                state["police_pursuit"] = not state["police_pursuit"]
            prev_p_key = p_now

            r_now = is_key_down(VK_R)
            if r_now and not prev_r_key:
                state["rev_beep_en"] = not state["rev_beep_en"]
            prev_r_key = r_now

            kbd_turbo = is_key_down(VK_SPACE)
            kbd_horn  = is_key_down(VK_H)

            # 2. Direct Keyboard Motion (ZERO artificial release delay!)
            q_down = is_key_down(VK_Q)
            e_down = is_key_down(VK_E)
            z_down = is_key_down(VK_Z)
            c_down = is_key_down(VK_C)
            w_down = is_key_down(VK_W)
            s_down = is_key_down(VK_S)
            a_down = is_key_down(VK_A)
            d_down = is_key_down(VK_D)

            if (w_down and s_down) or (a_down and d_down):
                kbd_cmd = CMD_STOP
            elif (w_down and d_down) or e_down: kbd_cmd = CMD_RIGHT_FRONT
            elif (w_down and a_down) or q_down: kbd_cmd = CMD_LEFT_FRONT
            elif (s_down and d_down) or c_down: kbd_cmd = CMD_RIGHT_BACK
            elif (s_down and a_down) or z_down: kbd_cmd = CMD_LEFT_BACK
            elif w_down:                        kbd_cmd = CMD_FORWARD
            elif s_down:                        kbd_cmd = CMD_BACKWARD
            elif a_down:                        kbd_cmd = CMD_PIVOT_LEFT
            elif d_down:                        kbd_cmd = CMD_PIVOT_RIGHT
            else:                               kbd_cmd = CMD_STOP

            # 3. Direct Cosmic Byte Ares Tri-Mode Poll (Zero Rumble, 5% DZ, Exact Inner Slowdown)
            ares_cmd = CMD_STOP
            ares_turbo = False
            ares_horn  = False
            ares_horn_mode = 0
            ares_left_cmd_pwm = 0
            ares_right_cmd_pwm = 0

            if xinput_dll is not None:
                if not ares_connected:
                    if perf_now - last_ares_scan >= 0.25:
                        last_ares_scan = perf_now
                        for slot in range(4):
                            if xinput_dll.XInputGetState(slot, ctypes.byref(x_state)) == 0:
                                ares_connected = True
                                ares_slot = slot
                                state["ares_connected"] = True
                                state["ares_slot"] = slot
                                break
                else:
                    if xinput_dll.XInputGetState(ares_slot, ctypes.byref(x_state)) != 0:
                        ares_connected = False
                        state["ares_connected"] = False
                        prev_lb = prev_rb = prev_y = prev_du = prev_dd = prev_dl = prev_dr = prev_start = prev_back = False
                        y_combo_used = False

                if ares_connected:
                    gp = x_state.Gamepad
                    btns = gp.wButtons

                    lb_now    = bool(btns & XINPUT_LB)
                    rb_now    = bool(btns & XINPUT_RB)
                    y_now     = bool(btns & XINPUT_Y)
                    du_now    = bool(btns & XINPUT_DPAD_UP)
                    dd_now    = bool(btns & XINPUT_DPAD_DOWN)
                    dl_now    = bool(btns & XINPUT_DPAD_LEFT)
                    dr_now    = bool(btns & XINPUT_DPAD_RIGHT)
                    start_now = bool(btns & XINPUT_START)
                    back_now  = bool(btns & XINPUT_BACK)

                    if lb_now and not prev_lb:
                        state["current_gear"] = max(1, state["current_gear"] - 1)
                    if rb_now and not prev_rb:
                        state["current_gear"] = min(9, state["current_gear"] + 1)

                    if start_now and not prev_start:
                        state["rev_beep_en"] = not state["rev_beep_en"]
                    if back_now and not prev_back:
                        state["police_pursuit"] = not state["police_pursuit"]

                    if y_now and not prev_y:
                        y_combo_used = False
                    if y_now:
                        if du_now and not prev_du:
                            state["police_pursuit"] = False; state["light_mode"] = 1; y_combo_used = True
                        elif dd_now and not prev_dd:
                            state["police_pursuit"] = False; state["light_mode"] = 3; y_combo_used = True
                        elif dl_now and not prev_dl:
                            state["police_pursuit"] = False; state["light_mode"] = 4; y_combo_used = True
                        elif dr_now and not prev_dr:
                            state["police_pursuit"] = False; state["light_mode"] = 5; y_combo_used = True
                    elif prev_y and not y_now:
                        if not y_combo_used:
                            state["police_pursuit"] = False
                            state["light_mode"] = 2 if state["light_mode"] == 0 else 0

                    prev_lb, prev_rb, prev_y = lb_now, rb_now, y_now
                    prev_du, prev_dd, prev_dl, prev_dr = du_now, dd_now, dl_now, dr_now
                    prev_start, prev_back = start_now, back_now

                    ares_turbo = bool(btns & XINPUT_A)
                    ares_brake = bool(btns & XINPUT_B)
                    ares_horn  = bool(btns & XINPUT_X)

                    if ares_horn:
                        if du_now:   ares_horn_mode = 1
                        elif dd_now: ares_horn_mode = 2
                        elif dl_now: ares_horn_mode = 3
                        elif dr_now: ares_horn_mode = 4
                        else:        ares_horn_mode = 0

                    if not ares_brake:
                        # Throttle: BOTH RT/LT Triggers AND Left Stick Y (LY), 5% Deadzone
                        trig_thr  = normalize_trigger(gp.bRightTrigger) - normalize_trigger(gp.bLeftTrigger)
                        stick_thr = normalize_axis(gp.sThumbLY, STICK_DEADZONE)
                        throttle  = trig_thr if abs(trig_thr) > 0.01 else stick_thr

                        # Steering: Right Stick X (RX) ONLY with 5% Deadzone (LX and RY disabled)
                        steer = normalize_axis(gp.sThumbRX, STICK_DEADZONE)

                        max_pwm = 255 if (ares_turbo or kbd_turbo) else GEARS[state["current_gear"]]['pwm']

                        if abs(throttle) > 0.01:
                            thr_mag = scale_to_motor_pwm(abs(throttle), max_pwm)
                            steer_mag = min(1.0, abs(steer))
                            # Exact proportional inner-wheel slowdown:
                            # Steer 10% Left -> Left slows 10%, Right stays 100% of throttle!
                            inner_mag = int(round(thr_mag * (1.0 - steer_mag)))
                            if steer < 0.0:
                                l_mag, r_mag = inner_mag, thr_mag
                            elif steer > 0.0:
                                l_mag, r_mag = thr_mag, inner_mag
                            else:
                                l_mag, r_mag = thr_mag, thr_mag

                            if throttle >= 0.0:
                                ares_left_cmd_pwm  = l_mag
                                ares_right_cmd_pwm = r_mag
                            else:
                                ares_left_cmd_pwm  = -l_mag
                                ares_right_cmd_pwm = -r_mag
                            ares_cmd = CMD_ANALOG
                        elif abs(steer) > 0.0:
                            # Zero-throttle stationary pivot spin
                            spin_mag = scale_to_motor_pwm(abs(steer), max_pwm)
                            if steer > 0.0:
                                ares_left_cmd_pwm  = spin_mag
                                ares_right_cmd_pwm = -spin_mag
                            else:
                                ares_left_cmd_pwm  = -spin_mag
                                ares_right_cmd_pwm = spin_mag
                            ares_cmd = CMD_ANALOG

            # 4. Build 8-Byte Control Frame
            turbo_active   = kbd_turbo or ares_turbo
            horn_active    = kbd_horn or (ares_connected and ares_horn)
            active_horn_id = ares_horn_mode if (ares_connected and ares_horn) else state["horn_type"]

            state["turbo_active"]       = turbo_active
            state["horn_active"]        = horn_active
            state["active_horn_id"]     = active_horn_id
            state["ares_left_cmd_pwm"]  = ares_left_cmd_pwm
            state["ares_right_cmd_pwm"] = ares_right_cmd_pwm

            common_aux_flags = (0x08 if state["rev_beep_en"] else 0) | (0x10 if horn_active else 0)
            aux_cmd_byte = (state["light_mode"] & 0x07) | ((active_horn_id & 0x07) << 3) | (0x40 if state["police_pursuit"] else 0)

            cur_gear = state["current_gear"]
            if kbd_cmd != CMD_STOP:
                state["active_cmd_id"] = kbd_cmd
                state["active_source"] = "KEYBOARD"
                frame_b1 = kbd_cmd
                frame_b2 = 255 if turbo_active else GEARS[cur_gear]['pwm']
                frame_b3 = cur_gear
                frame_b4 = (1 if turbo_active else 0) | common_aux_flags
            elif ares_cmd == CMD_ANALOG:
                state["active_cmd_id"] = CMD_ANALOG
                state["active_source"] = "ARES"
                flags = common_aux_flags
                if ares_left_cmd_pwm < 0:  flags |= 0x01
                if ares_right_cmd_pwm < 0: flags |= 0x02
                if turbo_active:           flags |= 0x04
                frame_b1 = CMD_ANALOG
                frame_b2 = min(255, abs(ares_left_cmd_pwm))
                frame_b3 = min(255, abs(ares_right_cmd_pwm))
                frame_b4 = flags
            else:
                state["active_cmd_id"] = CMD_STOP
                state["active_source"] = "IDLE"
                frame_b1 = CMD_STOP
                frame_b2 = 0
                frame_b3 = cur_gear
                frame_b4 = common_aux_flags

            payload = (frame_b1, frame_b2, frame_b3, frame_b4, aux_cmd_byte)
            dt_tx = perf_now - last_serial_tx
            changed = (payload != last_payload)

            # 5. Instant Event-Driven + Heartbeat Direct Transmission (Zero Queue Lag!)
            if (changed and dt_tx >= transport.tx_min_gap) or (dt_tx >= transport.tx_heartbeat):
                last_serial_tx = perf_now
                last_payload = payload
                pc_seq = (pc_seq + 1) & 0xFF
                seq_send_ts[pc_seq] = perf_now
                frame = bytes([0xAA, frame_b1, frame_b2, frame_b3, frame_b4, aux_cmd_byte, pc_seq, 0x55])
                try:
                    transport.write(frame)
                    state["total_sent"] += 1
                except (serial.SerialException, OSError):
                    if not transport.is_5g:
                        usb_disconnected.set()
                        cleanup_and_exit(f"\n\n>>> [DISCONNECTED] {transport.label} unplugged. Exiting cockpit...")
                        return
                except Exception:
                    pass

            time.sleep(0.001)

    except KeyboardInterrupt:
        cleanup_and_exit("\n\n>>> Teleoperation stopped safely.", send_stop=True)

if __name__ == '__main__':
    main()
