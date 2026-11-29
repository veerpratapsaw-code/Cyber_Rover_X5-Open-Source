"""
================================================================================
CYBERROVER X5 — VERSION 4.2: DUAL-INPUT 90 Hz PC COCKPIT (ARES + KEYBOARD)
================================================================================
Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
Target Platform: Windows 10 / 11 Laptop or PC (Python 3, Zero Extra Installs)
Subsystem      : Simultaneous Cosmic Byte Ares Tri-Mode (XInput) + Keyboard

FEATURES:
  1. Simultaneous Dual Control: Drive seamlessly from BOTH Cosmic Byte Ares
     Tri-Mode gamepad AND Laptop Keyboard (WASD) at the same time!
  2. Automatic Hot-Plug Detection: Built-in Windows xinput1_4.dll scanning.
     Plug/turn ON Ares anytime -> Proportional analog driving activates.
     Disconnect/turn OFF Ares -> Seamlessly falls back to Keyboard with 0 errors.
  3. 3 Gamepad Driving Styles Built-In Automatically:
     - Triggers + Stick : [RT] Gas, [LT] Reverse, [Left/Right Stick] Steer
     - 1-Stick Arcade   : [Left Stick] Up/Down/Left/Right
     - RC Dual-Stick    : [Left Stick Y] Throttle + [Right Stick X] Steer
     - [LB]/[RB] Gears 1-9 | [A] Turbo Sprint | [B] Instant Brake | [D-Pad] Step
================================================================================
"""

import sys
import time
import os
import ctypes

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("\n[ERROR] 'pyserial' library not found!")
    print("Run this command in terminal: pip install pyserial\n")
    sys.exit(1)

if os.name != 'nt':
    print("\n[ERROR] This PC Cockpit requires Windows for zero-lag ctypes & XInput polling.")
    sys.exit(1)

user32 = ctypes.windll.user32
user32.GetAsyncKeyState.restype = ctypes.c_short

try:
    winmm = ctypes.windll.winmm
    winmm.timeBeginPeriod(1)
except Exception:
    winmm = None

# ==============================================================================
# NATIVE WINDOWS XINPUT ENGINE (COSMIC BYTE ARES TRI-MODE — ZERO PIP INSTALLS!)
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
XINPUT_LB         = 0x0100
XINPUT_RB         = 0x0200
XINPUT_A          = 0x1000
XINPUT_B          = 0x2000
XINPUT_X          = 0x4000
XINPUT_Y          = 0x8000

def normalize_axis(raw_val, deadzone=0.15):
    """Map signed 16-bit stick [-32768..32767] to [-1.0..+1.0] with deadzone."""
    norm = max(-1.0, min(1.0, raw_val / 32767.0))
    if abs(norm) <= deadzone:
        return 0.0
    sign = 1.0 if norm > 0 else -1.0
    return sign * ((abs(norm) - deadzone) / (1.0 - deadzone))

def normalize_trigger(raw_val, deadzone=15):
    """Map unsigned 8-bit trigger [0..255] to [0.0..1.0]."""
    if raw_val <= deadzone:
        return 0.0
    return min(1.0, (raw_val - deadzone) / (255.0 - deadzone))

def scale_to_motor_pwm(mag, max_pwm):
    """Map [0.0..1.0] smoothly to [48..max_pwm] overcoming Johnson stiction."""
    if mag <= 0.01:
        return 0
    min_run = min(48, max_pwm)
    return int(round(min_run + mag * (max_pwm - min_run)))

# Virtual-Key Codes for Windows Keyboard
VK_SPACE    = 0x20
VK_LEFT     = 0x25
VK_UP       = 0x26
VK_RIGHT    = 0x27
VK_DOWN     = 0x28
VK_ESCAPE   = 0x1B

VK_0        = 0x30
VK_1        = 0x31
VK_9        = 0x39

VK_NUMPAD1  = 0x61
VK_NUMPAD2  = 0x62
VK_NUMPAD3  = 0x63
VK_NUMPAD4  = 0x64
VK_NUMPAD6  = 0x66
VK_NUMPAD7  = 0x67
VK_NUMPAD8  = 0x68
VK_NUMPAD9  = 0x69

VK_A        = 0x41
VK_C        = 0x43
VK_D        = 0x44
VK_E        = 0x45
VK_H        = 0x48
VK_L        = 0x4C
VK_Q        = 0x51
VK_S        = 0x53
VK_W        = 0x57
VK_Z        = 0x5A

def is_key_down(vk_code):
    return bool(user32.GetAsyncKeyState(vk_code) & 0x8000)

# Command IDs
CMD_STOP        = 0
CMD_FORWARD     = 1
CMD_BACKWARD    = 2
CMD_PIVOT_LEFT  = 3
CMD_PIVOT_RIGHT = 4
CMD_LEFT_FRONT  = 5
CMD_RIGHT_FRONT = 6
CMD_LEFT_BACK   = 7
CMD_RIGHT_BACK  = 8
CMD_ANALOG      = 9  # Proportional Dual-Stick / Trigger Drive (Ares)

CMD_DISPLAY_MAP = {
    CMD_STOP:        ('■ STOPPED      ', 'Dead-Man Safety Active'),
    CMD_FORWARD:     ('▲ FORWARD DRIVE', '[W / D-Pad] Moving Ahead'),
    CMD_BACKWARD:    ('▼ REVERSE DRIVE', '[S / D-Pad] Backing Up'),
    CMD_PIVOT_LEFT:  ('↺ LEFT PIVOT   ', '[A / D-Pad] Spin CCW'),
    CMD_PIVOT_RIGHT: ('↻ RIGHT PIVOT  ', '[D / D-Pad] Spin CW'),
    CMD_LEFT_FRONT:  ('↖ FRONT LEFT   ', '[W+A / Q] Curve Front Left'),
    CMD_RIGHT_FRONT: ('↗ FRONT RIGHT  ', '[W+D / E] Curve Front Right'),
    CMD_LEFT_BACK:   ('↙ BACK LEFT    ', '[S+A / Z] Curve Back Left'),
    CMD_RIGHT_BACK:  ('↘ BACK RIGHT   ', '[S+D / C] Curve Back Right'),
    CMD_ANALOG:      ('◈ ARES ANALOG  ', 'Proportional Stick / Trigger')
}

GEARS = {
    1: {'pwm': 70,  'speed_kmh': 3.11, 'desc': 'Tactical Crawl'},
    2: {'pwm': 90,  'speed_kmh': 4.00, 'desc': 'Indoor Creep'},
    3: {'pwm': 115, 'speed_kmh': 5.11, 'desc': 'Slow Patrol'},
    4: {'pwm': 140, 'speed_kmh': 6.22, 'desc': 'Standard Drive'},
    5: {'pwm': 165, 'speed_kmh': 7.33, 'desc': 'Comfort Cruise'},
    6: {'pwm': 190, 'speed_kmh': 8.44, 'desc': 'Fast Transit'},
    7: {'pwm': 215, 'speed_kmh': 9.55, 'desc': 'High Speed'},
    8: {'pwm': 235, 'speed_kmh': 10.44, 'desc': 'Overdrive'},
    9: {'pwm': 255, 'speed_kmh': 11.31, 'desc': 'Max Sprint / Turbo'}
}

TARGET_HZ = 90
TX_INTERVAL_SEC = 1.0 / TARGET_HZ

def find_serial_ports():
    return [p.device for p in serial.tools.list_ports.comports()]

def main():
    os.system('cls')
    print("=" * 76)
    print("  CYBERROVER X5 — VERSION 4.2: DUAL-INPUT 90 Hz COCKPIT (ARES + KEYBOARD) ")
    print("  Lead Architect : Veer Pratap Saw | Katras / Ramgarh, Jharkhand          ")
    print("=" * 76)

    ports = find_serial_ports()
    if not ports:
        print("\n[!] No USB Serial COM ports found! Plug in your 38-pin ESP32 Dongle.\n")
        try: input("Press ENTER to exit...")
        except Exception: pass
        if winmm: winmm.timeEndPeriod(1)
        sys.exit(1)

    print("\nDetected USB Serial Ports:")
    for idx, p in enumerate(ports):
        print(f"  [{idx + 1}] {p}")

    choice = 0
    if len(ports) == 1:
        print(f"\n>>> Auto-selected connected port: {ports[0]}")
    else:
        try:
            sel = int(input(f"\nSelect Port [1-{len(ports)}]: ")) - 1
            choice = max(0, min(sel, len(ports) - 1))
        except ValueError:
            choice = 0

    port_name = ports[choice]
    print(f"\n>>> Opening {port_name} at 115200 baud...")
    try:
        ser = serial.Serial(port_name, 115200, timeout=0)
        time.sleep(1.0)
    except Exception as e:
        print(f"\n[ERROR] Could not open {port_name}: {e}")
        print("Close Arduino IDE Serial Monitor if it is holding the port open!")
        if winmm: winmm.timeEndPeriod(1)
        try: input("Press ENTER to exit...")
        except Exception: pass
        sys.exit(1)

    ser.reset_input_buffer()

    current_gear = 5
    active_cmd_id = CMD_STOP
    active_source = "IDLE"
    turbo_active = False
    link_status = "INITIALIZING"
    total_acks = 0
    total_sent = 0
    rover_battery = "12.4V"
    telemetry_l_pwm = 0
    telemetry_r_pwm = 0
    telemetry_l_current = 0.0
    telemetry_r_current = 0.0
    last_ack_time = 0

    # Gamepad tracking
    ares_connected = False
    ares_slot = 0
    last_ares_scan = 0
    prev_lb = False
    prev_rb = False
    prev_y  = False
    prev_l_key = False
    led_on = False
    horn_on = False
    ares_left_cmd_pwm = 0
    ares_right_cmd_pwm = 0
    x_state = XINPUT_STATE()

    last_hud_render = 0
    last_serial_tx = 0
    rx_buffer = ""

    last_w_time = 0
    last_s_time = 0
    last_a_time = 0
    last_d_time = 0

    def render_hud(gear, turbo, cmd_id, src, status, acks, sent, bat, ml, mr, il, ir, gp_ok, gp_slot, al, ar, led_state, horn_state):
        gear_info = GEARS[gear]
        if cmd_id == CMD_ANALOG:
            peak_pwm = max(abs(al), abs(ar))
            actual_kmh = (peak_pwm / 255.0) * 11.31
        else:
            actual_kmh = 11.31 if turbo else (0.00 if cmd_id == CMD_STOP else gear_info['speed_kmh'])

        cmd_display, cmd_sub = CMD_DISPLAY_MAP.get(cmd_id, ('IDLE', ''))

        if status == "ACK_OK" and acks > 0:
            link_str = "ONLINE (SOLID 20Hz)"
            sig_bar  = "ESP-NOW Ch 1 [★ SOLID LINK]"
        else:
            link_str = "SEARCHING / NO ACK"
            sig_bar  = "WAITING FOR ROVER..."

        ares_str = f"CONNECTED (Slot {gp_slot}) [Stick/Trigger Ready]" if gp_ok else "NOT CONNECTED (Using Keyboard Fallback)"
        aux_str  = f"LED: {'ON ' if led_state else 'OFF'} | HORN: {'BEEPING!' if horn_state else 'SILENT  '}"

        total_current = il + ir
        filled_bars = int(min(20, max(0, (total_current / 15.0) * 20)))
        load_bar = "█" * filled_bars + "░" * (20 - filled_bars)

        print("\033[H", end="")
        print("=" * 76 + "\033[K")
        print(f"  CYBERROVER X5 — V4.2 ESP-NOW COCKPIT ({TARGET_HZ} Hz | ARES + KEYBOARD)      \033[K")
        print("=" * 76 + "\033[K")
        print(f"  RADIO LINK       : {sig_bar:<28} STATUS: {link_str:<19}\033[K")
        print(f"  ARES TRI-MODE    : {ares_str:<55}\033[K")
        print(f"  ROVER BATTERY    : {bat:<26} TOTAL CURRENT: {total_current:5.2f} A\033[K")
        print(f"  CURRENT LOAD     : [{load_bar}] {total_current:4.1f}A / 15.0A MAX\033[K")
        print(f"  BTS7960 TELEMETRY: LEFT: {ml:+4d} PWM ({il:4.2f} A) | RIGHT: {mr:+4d} PWM ({ir:4.2f} A)\033[K")
        print("-" * 76 + "\033[K")
        print(f"  ACTIVE GEAR      : [{gear}/9] {gear_info['desc']:<15} MAX PWM: {gear_info['pwm']}/255\033[K")
        turbo_str = ">>> ACTIVE! (100% SPRINT) <<<" if turbo else "OFF (SPACE / ARES [A] Turbo)"
        print(f"  TURBO & AUX      : {turbo_str:<29} | {aux_str}\033[K")
        print(f"  DRIVETRAIN STATE : {cmd_display:<18} [{src:<8}] {cmd_sub:<22}\033[K")
        print("-" * 76 + "\033[K")
        print("  ARES     : [RT/LT/Stick] Drive | [LB/RB] Gear | [A] Turbo [B] Brake         \033[K")
        print("             [Y] Lights Toggle   | [X] Horn     | [D-Pad] Step Drive        \033[K")
        print("  KEYBOARD : [WASD] Drive | [Q/E/Z/C] Turns | [L] Lights [H] Horn | [ESC] Exit\033[K")
        print("=" * 76 + "\033[K")
        print(f"  Dongle: {port_name} | Sent = {sent} | ACKs = {acks} | Est: {actual_kmh:5.2f} km/h\033[K")

    os.system('cls')
    print("\n" * 19)

    try:
        while True:
            now = time.time()

            if is_key_down(VK_ESCAPE):
                ser.write(bytes([0xAA, CMD_STOP, 0, current_gear, 0, 0x55]))
                print("\n\n>>> ESC Pressed. Exiting safely...")
                ser.close()
                if winmm: winmm.timeEndPeriod(1)
                return

            # 1. Poll Keyboard Gears (1-9)
            for g in range(1, 10):
                if is_key_down(VK_0 + g) or is_key_down(VK_NUMPAD1 + (g - 1)):
                    current_gear = g
                    break

            kbd_turbo = is_key_down(VK_SPACE)
            l_key_now = is_key_down(VK_L)
            if l_key_now and not prev_l_key:
                led_on = not led_on
            prev_l_key = l_key_now
            kbd_horn = is_key_down(VK_H)

            # 2. Poll Keyboard Motion
            q_down = is_key_down(VK_Q) or is_key_down(VK_NUMPAD7)
            e_down = is_key_down(VK_E) or is_key_down(VK_NUMPAD9)
            z_down = is_key_down(VK_Z) or is_key_down(VK_NUMPAD1)
            c_down = is_key_down(VK_C) or is_key_down(VK_NUMPAD3)

            w_down = is_key_down(VK_W) or is_key_down(VK_UP) or is_key_down(VK_NUMPAD8)
            s_down = is_key_down(VK_S) or is_key_down(VK_DOWN) or is_key_down(VK_NUMPAD2)
            a_down = is_key_down(VK_A) or is_key_down(VK_LEFT) or is_key_down(VK_NUMPAD4)
            d_down = is_key_down(VK_D) or is_key_down(VK_RIGHT) or is_key_down(VK_NUMPAD6)

            if w_down: last_w_time = now
            if s_down: last_s_time = now
            if a_down: last_a_time = now
            if d_down: last_d_time = now

            if (w_down and s_down) or (a_down and d_down):
                kbd_cmd = CMD_STOP
            else:
                w_held = w_down or ((now - last_w_time) < 0.045 and not s_down)
                s_held = s_down or ((now - last_s_time) < 0.045 and not w_down)
                a_held = a_down or ((now - last_a_time) < 0.045 and not d_down)
                d_held = d_down or ((now - last_d_time) < 0.045 and not a_down)

                if (w_held and d_held) or e_down:   kbd_cmd = CMD_RIGHT_FRONT
                elif (w_held and a_held) or q_down: kbd_cmd = CMD_LEFT_FRONT
                elif (s_held and d_held) or c_down: kbd_cmd = CMD_RIGHT_BACK
                elif (s_held and a_held) or z_down: kbd_cmd = CMD_LEFT_BACK
                elif w_down:                        kbd_cmd = CMD_FORWARD
                elif s_down:                        kbd_cmd = CMD_BACKWARD
                elif a_down:                        kbd_cmd = CMD_PIVOT_LEFT
                elif d_down:                        kbd_cmd = CMD_PIVOT_RIGHT
                else:                               kbd_cmd = CMD_STOP

            # 3. Poll Cosmic Byte Ares Tri-Mode via Windows XInput (Hot-Plug Safe)
            ares_cmd = CMD_STOP
            ares_turbo = False
            ares_left_cmd_pwm = 0
            ares_right_cmd_pwm = 0

            if xinput_dll is not None:
                if not ares_connected:
                    if now - last_ares_scan >= 0.25:
                        last_ares_scan = now
                        for slot in range(4):
                            if xinput_dll.XInputGetState(slot, ctypes.byref(x_state)) == 0:
                                ares_connected = True
                                ares_slot = slot
                                break
                else:
                    if xinput_dll.XInputGetState(ares_slot, ctypes.byref(x_state)) != 0:
                        ares_connected = False
                        prev_lb = False
                        prev_rb = False

                if ares_connected:
                    gp = x_state.Gamepad
                    btns = gp.wButtons

                    # LB / RB Gear Shifting (Edge-triggered)
                    lb_now = bool(btns & XINPUT_LB)
                    rb_now = bool(btns & XINPUT_RB)
                    if lb_now and not prev_lb:
                        current_gear = max(1, current_gear - 1)
                    if rb_now and not prev_rb:
                        current_gear = min(9, current_gear + 1)
                    prev_lb = lb_now
                    prev_rb = rb_now

                    ares_turbo = bool(btns & XINPUT_A)
                    ares_brake = bool(btns & XINPUT_B)
                    ares_horn  = bool(btns & XINPUT_X)
                    y_now      = bool(btns & XINPUT_Y)
                    if y_now and not prev_y:
                        led_on = not led_on
                    prev_y = y_now

                    if not ares_brake:
                        # Check D-Pad first for digital step driving
                        du = bool(btns & XINPUT_DPAD_UP)
                        dd = bool(btns & XINPUT_DPAD_DOWN)
                        dl = bool(btns & XINPUT_DPAD_LEFT)
                        dr = bool(btns & XINPUT_DPAD_RIGHT)

                        if du and dr:   ares_cmd = CMD_RIGHT_FRONT
                        elif du and dl: ares_cmd = CMD_LEFT_FRONT
                        elif dd and dr: ares_cmd = CMD_RIGHT_BACK
                        elif dd and dl: ares_cmd = CMD_LEFT_BACK
                        elif du:        ares_cmd = CMD_FORWARD
                        elif dd:        ares_cmd = CMD_BACKWARD
                        elif dl:        ares_cmd = CMD_PIVOT_LEFT
                        elif dr:        ares_cmd = CMD_PIVOT_RIGHT
                        else:
                            # Proportional Triggers + Sticks
                            rt = normalize_trigger(gp.bRightTrigger)
                            lt = normalize_trigger(gp.bLeftTrigger)
                            if rt > 0.0 or lt > 0.0:
                                throttle = rt - lt
                            else:
                                throttle = normalize_axis(gp.sThumbLY, 0.15)

                            lx = normalize_axis(gp.sThumbLX, 0.15)
                            rx = normalize_axis(gp.sThumbRX, 0.15)
                            steer = rx if abs(rx) >= abs(lx) else lx

                            if abs(throttle) > 0.01 or abs(steer) > 0.01:
                                # Match reverse curve feel with keyboard [S+D]/[S+A]
                                steer_eff = -steer if throttle < -0.15 else steer
                                left_mix  = max(-1.0, min(1.0, throttle + steer_eff))
                                right_mix = max(-1.0, min(1.0, throttle - steer_eff))

                                max_pwm = 255 if (ares_turbo or kbd_turbo) else GEARS[current_gear]['pwm']
                                l_mag = scale_to_motor_pwm(abs(left_mix), max_pwm)
                                r_mag = scale_to_motor_pwm(abs(right_mix), max_pwm)

                                ares_left_cmd_pwm  = -l_mag if left_mix < 0 else l_mag
                                ares_right_cmd_pwm = -r_mag if right_mix < 0 else r_mag
                                ares_cmd = CMD_ANALOG

            # 4. Dual-Input Arbitration (Keyboard + Ares Simultaneous Support)
            turbo_active = kbd_turbo or ares_turbo
            horn_on = kbd_horn or (ares_connected and ares_horn)
            aux_bits = (0x08 if led_on else 0) | (0x10 if horn_on else 0)

            if kbd_cmd != CMD_STOP:
                active_cmd_id = kbd_cmd
                active_source = "KEYBOARD"
                frame_b1 = active_cmd_id
                frame_b2 = 255 if turbo_active else GEARS[current_gear]['pwm']
                frame_b3 = current_gear
                frame_b4 = (1 if turbo_active else 0) | aux_bits
            elif ares_cmd == CMD_ANALOG:
                active_cmd_id = CMD_ANALOG
                active_source = "ARES"
                flags = aux_bits
                if ares_left_cmd_pwm < 0:  flags |= 0x01
                if ares_right_cmd_pwm < 0: flags |= 0x02
                if turbo_active:           flags |= 0x04
                frame_b1 = CMD_ANALOG
                frame_b2 = min(255, abs(ares_left_cmd_pwm))
                frame_b3 = min(255, abs(ares_right_cmd_pwm))
                frame_b4 = flags
            elif ares_cmd != CMD_STOP:
                active_cmd_id = ares_cmd
                active_source = "ARES-PAD"
                frame_b1 = active_cmd_id
                frame_b2 = 255 if turbo_active else GEARS[current_gear]['pwm']
                frame_b3 = current_gear
                frame_b4 = (1 if turbo_active else 0) | aux_bits
            else:
                active_cmd_id = CMD_STOP
                active_source = "IDLE"
                frame_b1 = CMD_STOP
                frame_b2 = 0
                frame_b3 = current_gear
                frame_b4 = aux_bits

            # 5. Transmit 6-Byte Binary Frame at 90 Hz
            if now - last_serial_tx >= TX_INTERVAL_SEC:
                last_serial_tx = now
                frame = bytes([0xAA, frame_b1, frame_b2, frame_b3, frame_b4, 0x55])
                try:
                    ser.write(frame)
                    total_sent += 1
                except Exception:
                    pass

            # 6. Read Telemetry from Dongle
            if ser.in_waiting:
                try:
                    raw_data = ser.read(ser.in_waiting).decode('utf-8', errors='ignore')
                    rx_buffer += raw_data
                    while '\n' in rx_buffer:
                        line, rx_buffer = rx_buffer.split('\n', 1)
                        line = line.strip()
                        if line.startswith("STAT:"):
                            parts = line[5:].split(',')
                            for p in parts:
                                if p == "ACK_OK":
                                    link_status = "ACK_OK"
                                    last_ack_time = now
                                elif p == "NO_ACK":
                                    if now - last_ack_time > 0.5:
                                        link_status = "NO_ACK"
                                elif p.startswith("BAT:"):
                                    rover_battery = p[4:]
                                elif p.startswith("ACKS:"):
                                    try: total_acks = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("ML:"):
                                    try: telemetry_l_pwm = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("MR:"):
                                    try: telemetry_r_pwm = int(p.split(':')[1])
                                    except Exception: pass
                                elif p.startswith("IL:"):
                                    try:
                                        val = p[3:]
                                        if val.endswith('A'): val = val[:-1]
                                        telemetry_l_current = float(val)
                                    except Exception: pass
                                elif p.startswith("IR:"):
                                    try:
                                        val = p[3:]
                                        if val.endswith('A'): val = val[:-1]
                                        telemetry_r_current = float(val)
                                    except Exception: pass
                except Exception:
                    pass

            # 7. Render HUD (~15 Hz)
            if now - last_hud_render >= 0.066:
                last_hud_render = now
                render_hud(current_gear, turbo_active, active_cmd_id, active_source, link_status,
                           total_acks, total_sent, rover_battery, telemetry_l_pwm, telemetry_r_pwm,
                           telemetry_l_current, telemetry_r_current, ares_connected, ares_slot,
                           ares_left_cmd_pwm, ares_right_cmd_pwm, led_on, horn_on)

            time.sleep(0.001)

    except KeyboardInterrupt:
        try:
            ser.write(bytes([0xAA, CMD_STOP, 0, current_gear, 0, 0x55]))
            ser.close()
        except Exception:
            pass
        if winmm: winmm.timeEndPeriod(1)
        print("\n\n>>> Teleoperation stopped safely.")

if __name__ == '__main__':
    main()
