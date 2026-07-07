# ESP32-S3 WiFi LED Controller

This project runs on an ESP32-S3 board and exposes a WiFi HTTP + WebSocket server that controls a set of LEDs. It is the WiFi counterpart of the BLE version on the `main` branch.

## What this project does

- Initializes 5 LEDs on ESP32-S3 GPIO pins
- Connects to WiFi (or starts AP mode if connection fails)
- Starts an HTTP server with REST API endpoints for LED control
- Starts a WebSocket server for real-time notifications
- Serves an embedded web dashboard for browser-based control
- Registers mDNS so the device is reachable at `edgehax-s3.local`

## Hardware and pin mapping

The LEDs are connected to these GPIOs:

- `GPIO 40` — LED 0
- `GPIO 41` — LED 1
- `GPIO 42` — LED 2
- `GPIO 43` — LED 3 (active-low)
- `GPIO 44` — LED 4 (active-low)

> Note: GPIO 39 is not used because it is input-only on ESP32-S3.

## WiFi configuration

Edit these constants in `src/main.cpp` before uploading:

```cpp
const char* WIFI_SSID     = "YOUR_SSID";
const char* WIFI_PASSWORD = "YOUR_PASSWORD";
```

If WiFi connection fails after 20 seconds, the device starts in **AP mode**:
- Network: `EdgeHax-S3-Setup`
- Password: `edgehax123`
- Dashboard: `http://192.168.4.1`

## REST API endpoints

### GET /api/status
Returns device status and uptime.
```json
{ "uptime": 12345, "status": "ready", "device": "EdgeHax-S3", "ip": "192.168.1.x" }
```

### GET /api/leds
Returns current LED states.
```json
{ "leds": [{"index":0,"pin":40,"on":false,"activeLow":false}, ...] }
```

### POST /api/command
Send LED commands. Body is JSON:

| Command | JSON Body | Description |
|---|---|---|
| PING | `{"cmd": 1}` | Status becomes "pong" |
| Rename | `{"cmd": 2, "payload": "newname"}` | Update status text |
| All ON | `{"cmd": 3}` | Turn all LEDs on |
| All OFF | `{"cmd": 4}` | Turn all LEDs off |
| Toggle | `{"cmd": 5, "index": 2}` | Toggle LED at index |
| Set | `{"cmd": 6, "index": 1, "state": 1}` | Set LED on/off |

### POST /api/rw
Echo endpoint. Returns whatever JSON you send.

### GET /api/blink
Returns blink feedback state: `{"enabled": true}`

### POST /api/blink
Control blink feedback: `{"cmd": 0}` disable, `{"cmd": 1}` enable, `{"cmd": 2}` toggle.

## WebSocket (port 81)

Connect to `ws://<device-ip>:81/` for real-time notifications.

### Incoming messages (from device)
Every 2 seconds while connected:
```json
{ "tick": 1, "status": "ready", "uptime": 12345, "leds": [false, false, false, false, false] }
```

### Outgoing messages (to device)
You can also send commands via WebSocket:
```json
{ "type": "command", "cmd": 3 }
{ "type": "command", "cmd": 5, "index": 2 }
{ "type": "blink", "cmd": 1 }
```

## Web dashboard

Open `http://edgehax-s3.local` (or the device IP) in any browser to access the built-in dashboard with:
- Real-time LED state display
- Toggle individual LEDs
- All ON / All OFF buttons
- Blink feedback control
- Live WebSocket status log

## LED blink feedback

Same as the BLE version:
- HTTP read operations blink LED 0 (`GPIO 40`)
- HTTP write operations blink LED 1 (`GPIO 41`)
- WebSocket notifications cycle through all LEDs

## Build and upload

This project uses PlatformIO.

1. Open the workspace in VS Code.
2. Edit WiFi credentials in `src/main.cpp`.
3. Build with PlatformIO build command.
4. Upload to the board.

## Serial monitor

Use the serial monitor at `115200` baud to see WiFi connection status, HTTP requests, WebSocket events, and command activity.

## Branches

- `main` — BLE version
- `wifi` — WiFi version (this branch)
