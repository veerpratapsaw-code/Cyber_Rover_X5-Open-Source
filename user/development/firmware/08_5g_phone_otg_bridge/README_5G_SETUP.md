# CyberRover X5 — 5G Internet Control Setup (Tailscale UDP + Phone USB-OTG)

**Your Verified Tailscale Nodes:**
* **Windows Laptop (`laptop-pr6tvu2n`):** `100.76.181.47`
* **Rover 5G Phone (`Android 16`, rename from `laptop-x1504za-asus`):** `100.99.35.120`

---

## 1. Rename Your Phone in Tailscale Console (Optional Cleanup)
1. Open `https://console.tailscale.com/admin/machines` on your laptop.
2. Click the **`...`** menu on the **`laptop-x1504za-asus` (`Android 16`)** row.
3. Click **Edit machine name...**, uncheck **Auto-generate from OS hostname**, type **`cyberrover-phone`**, and click **Update machine name**.

---

## 2. One-Time Phone Setup in Termux (**Install Termux & Termux:API from F-Droid**)
> **Important:** Install **both** `Termux` and `Termux:API` from **F-Droid** (not Google Play Store, because the Play Store version does not support `termux-usb`).

Run these commands inside Termux on your rover phone:
```bash
pkg update -y && pkg upgrade -y
pkg install -y termux-api libusb clang
```

Copy `otg_bridge.c` and `start_5g_bridge.sh` to your phone (for example into `~/5g_bridge/` via WhatsApp/Drive/USB/git clone), then run:
```bash
chmod +x start_5g_bridge.sh
```

*(Tip: Also run `termux-wake-lock` before driving so Android does not sleep the CPU while Chrome VDO.Ninja is in the foreground!)*

---

## 3. Launch Order for 5G Driving
1. **Power ON Rover** (3S battery) and plug `Phone USB-C` $\rightarrow$ `OTG Adapter` $\rightarrow$ `Micro-USB Cable` $\rightarrow$ `30-pin ESP32`.
2. **Verify Tailscale is ON** on both phone (`100.99.35.120`) and laptop (`100.76.181.47`).
3. **In Termux on Phone:**
   ```bash
   termux-wake-lock
   ./start_5g_bridge.sh
   ```
   Tap **OK** on the Android USB permission popup. You should see:
   `[5G OTG] Peer:waiting | UDP_IN:0 ...`
4. **In Chrome on Phone (Split-Screen or Background/PiP — see note below!):**
   Open:
   `https://vdo.ninja/?push=cyberrover5&webcam&facing=back&quality=2&maxframerate=60&audiodevice=0&autostart`
   *(Tip: Put Termux running in the background after starting `termux-wake-lock` + `./start_5g_bridge.sh`, and keep Chrome in the foreground so Android keeps the camera active!)*
5. **On Your Laptop:**
   Run `LAUNCH_V3_COCKPIT.bat` (or `LAUNCH_COCKPIT.bat`), select **`[2] 5G Internet (Tailscale UDP)`**, enter **`100.99.35.120`**, and drive with your Cosmic Byte Ares + Unified VDO.Ninja Sunlight Web HUD!
