#!/data/data/com.termux/files/usr/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$SCRIPT_DIR"

if [ ! -f ./otg_bridge ]; then
  echo "[*] Compiling otg_bridge..."
  clang otg_bridge.c -lusb-1.0 -O2 -o otg_bridge
fi

DEV=$(termux-usb -l | grep -o '/dev/bus/usb/[0-9]*/[0-9]*' | head -n 1 || true)
if [ -z "$DEV" ]; then
  echo "[!] No USB OTG device detected. Plug ESP32 into phone OTG and retry."
  exit 1
fi

echo "[*] Detected USB Device: $DEV"
echo "[*] Requesting Android USB permission..."
termux-usb -r "$DEV"
echo "[*] Starting 5G Tailscale UDP <-> USB-OTG Bridge (921600 baud, UDP 5005)..."
exec termux-usb -e ./otg_bridge "$DEV"
