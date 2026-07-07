#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <ArduinoJson.h>
#include "credentials.h"

// ─── WiFi credentials ───────────────────────────────────────────────
// Loaded from include/credentials.h (gitignored — edit that file).
const char* wifi_ssid     = WIFI_SSID;
const char* wifi_password = WIFI_PASSWORD;
const char* DEVICE_NAME   = "EdgeHax-S3";
const char* MDNS_HOSTNAME = "edgehax-s3";  // edgehax-s3.local

// ─── LED configuration (unchanged from BLE version) ─────────────────
struct LedConfig {
    int pin;
    bool activeLow;
};

const LedConfig ledPins[] = {
    {40, false},
    {41, false},
    {42, false},
    {43, true},
    {44, true}
};
const size_t ledCount = sizeof(ledPins) / sizeof(ledPins[0]);
bool ledStates[ledCount] = {false};

// ─── Server objects ─────────────────────────────────────────────────
WebServer server(80);
WebSocketsServer webSocket(81);

// ─── State ──────────────────────────────────────────────────────────
static bool clientConnected = false;
static String statusValue   = "idle";
static bool blinkEnabled    = true;
static size_t notifyBlinkIndex = 0;
const unsigned long notifyInterval = 2000;

// ─── LED helpers (unchanged from BLE version) ───────────────────────
inline int ledOnState(bool activeLow)  { return activeLow ? LOW : HIGH; }
inline int ledOffState(bool activeLow) { return activeLow ? HIGH : LOW; }

void blinkLed(size_t index, unsigned long durationMs = 100) {
    if (!blinkEnabled || index >= ledCount) return;
    bool previousOn = ledStates[index];
    digitalWrite(ledPins[index].pin, ledOnState(ledPins[index].activeLow));
    delay(durationMs);
    int restoreState = previousOn ? ledOnState(ledPins[index].activeLow) : ledOffState(ledPins[index].activeLow);
    digitalWrite(ledPins[index].pin, restoreState);
}

inline size_t getReadBlinkLed()   { return 0; }
inline size_t getWriteBlinkLed()  { return 1; }
inline size_t getNotifyBlinkLed() { return notifyBlinkIndex % ledCount; }

void setLedState(size_t index, bool on) {
    if (index >= ledCount) { Serial.printf("[LED] Invalid index %u\n", (unsigned)index); return; }
    ledStates[index] = on;
    digitalWrite(ledPins[index].pin, on ? ledOnState(ledPins[index].activeLow) : ledOffState(ledPins[index].activeLow));
    Serial.printf("[LED] GPIO %d -> %s\n", ledPins[index].pin, on ? "ON" : "OFF");
}

void setAllLeds(bool on) {
    for (size_t i = 0; i < ledCount; ++i) setLedState(i, on);
}

void updateStatus(const String& value) {
    statusValue = value;
}

void initLeds() {
    for (size_t i = 0; i < ledCount; ++i) {
        pinMode(ledPins[i].pin, OUTPUT);
        digitalWrite(ledPins[i].pin, ledOffState(ledPins[i].activeLow));
        Serial.printf("[LED] GPIO %d initialized as OUTPUT\n", ledPins[i].pin);
    }
}

// ─── Command handler (same logic as BLE version) ────────────────────
void handleCommand(uint8_t cmdId, const String& payload) {
    Serial.printf("[CMD] id=0x%02X\n", cmdId);
    switch (cmdId) {
        case 0x01:
            Serial.println("[CMD] PING");
            updateStatus("pong");
            break;
        case 0x02:
            Serial.print("[CMD] Rename = "); Serial.println(payload);
            updateStatus("name:" + payload);
            break;
        case 0x03:
            Serial.println("[CMD] All LEDs ON");
            setAllLeds(true);
            updateStatus("leds:on");
            break;
        case 0x04:
            Serial.println("[CMD] All LEDs OFF");
            setAllLeds(false);
            updateStatus("leds:off");
            break;
        case 0x05: {
            int index = payload.toInt();
            if (index >= 0 && (size_t)index < ledCount) {
                setLedState(index, !ledStates[index]);
                updateStatus(String("led") + index + ":" + (ledStates[index] ? "on" : "off"));
            } else {
                updateStatus("led:invalid-index");
            }
            break;
        }
        case 0x06: {
            // payload = "index,state"  e.g. "2,1"
            int commaPos = payload.indexOf(',');
            if (commaPos > 0) {
                int index = payload.substring(0, commaPos).toInt();
                bool on = payload.substring(commaPos + 1).toInt() != 0;
                if (index >= 0 && (size_t)index < ledCount) {
                    setLedState(index, on);
                    updateStatus(String("led") + index + ":" + (on ? "on" : "off"));
                } else {
                    updateStatus("led:invalid-index");
                }
            }
            break;
        }
        default:
            Serial.println("[CMD] Unknown"); updateStatus("unknown"); break;
    }
}

void handleBlinkControl(uint8_t cmd) {
    switch (cmd) {
        case 0x00: blinkEnabled = false; updateStatus("blink:off"); break;
        case 0x01: blinkEnabled = true;  updateStatus("blink:on");  break;
        case 0x02: blinkEnabled = !blinkEnabled;
                   updateStatus(String("blink:") + (blinkEnabled ? "on" : "off")); break;
        default: Serial.printf("[BLINK] Unknown 0x%02X\n", cmd); break;
    }
    Serial.printf("[BLINK] %s\n", blinkEnabled ? "enabled" : "disabled");
}

// ─── HTTP Route Handlers ────────────────────────────────────────────
void sendCors() {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
    server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void handleGetStatus() {
    blinkLed(getReadBlinkLed());
    sendCors();
    JsonDocument doc;
    doc["uptime"] = millis();
    doc["status"] = statusValue;
    doc["device"] = DEVICE_NAME;
    doc["ip"] = WiFi.localIP().toString();
    String out; serializeJson(doc, out);
    server.send(200, "application/json", out);
    Serial.println("[HTTP] GET /api/status");
}

void handleGetLeds() {
    blinkLed(getReadBlinkLed());
    sendCors();
    JsonDocument doc;
    JsonArray arr = doc["leds"].to<JsonArray>();
    for (size_t i = 0; i < ledCount; ++i) {
        JsonObject led = arr.add<JsonObject>();
        led["index"] = i;
        led["pin"] = ledPins[i].pin;
        led["on"] = ledStates[i];
        led["activeLow"] = ledPins[i].activeLow;
    }
    String out; serializeJson(doc, out);
    server.send(200, "application/json", out);
    Serial.println("[HTTP] GET /api/leds");
}

void handlePostRw() {
    blinkLed(getWriteBlinkLed());
    sendCors();
    String body = server.arg("plain");
    Serial.printf("[HTTP] POST /api/rw body=%s\n", body.c_str());
    // Echo back
    server.send(200, "application/json", body);
}

void handlePostCommand() {
    blinkLed(getWriteBlinkLed());
    sendCors();
    String body = server.arg("plain");
    Serial.printf("[HTTP] POST /api/command body=%s\n", body.c_str());

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, body);
    if (err) {
        server.send(400, "application/json", "{\"error\":\"invalid json\"}");
        return;
    }

    uint8_t cmd = doc["cmd"] | 0;
    String payload = doc["payload"] | "";
    // For toggle/set commands, also accept "index" and "state" fields
    if (cmd == 0x05 && doc["index"].is<int>()) {
        payload = String((int)doc["index"]);
    } else if (cmd == 0x06 && doc["index"].is<int>()) {
        int state = doc["state"] | 0;
        payload = String((int)doc["index"]) + "," + String(state);
    }

    handleCommand(cmd, payload);

    JsonDocument resp;
    resp["ok"] = true;
    resp["status"] = statusValue;
    // Include current LED states
    JsonArray arr = resp["leds"].to<JsonArray>();
    for (size_t i = 0; i < ledCount; ++i) arr.add(ledStates[i]);
    String out; serializeJson(resp, out);
    server.send(200, "application/json", out);
}

void handleGetBlink() {
    sendCors();
    JsonDocument doc;
    doc["enabled"] = blinkEnabled;
    String out; serializeJson(doc, out);
    server.send(200, "application/json", out);
}

void handlePostBlink() {
    blinkLed(getWriteBlinkLed());
    sendCors();
    String body = server.arg("plain");
    JsonDocument doc;
    deserializeJson(doc, body);
    uint8_t cmd = doc["cmd"] | 0;
    handleBlinkControl(cmd);
    JsonDocument resp;
    resp["ok"] = true;
    resp["enabled"] = blinkEnabled;
    String out; serializeJson(resp, out);
    server.send(200, "application/json", out);
}

void handleOptions() {
    sendCors();
    server.send(204, "", "");
}

// ─── Dashboard HTML ─────────────────────────────────────────────────
const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>EdgeHax-S3 WiFi Dashboard</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:'Segoe UI',system-ui,sans-serif;background:#0f0f1a;color:#e0e0e0;min-height:100vh;display:flex;flex-direction:column;align-items:center;padding:20px}
h1{font-size:1.6rem;background:linear-gradient(135deg,#6366f1,#8b5cf6,#a78bfa);-webkit-background-clip:text;-webkit-text-fill-color:transparent;margin-bottom:6px}
.subtitle{color:#888;font-size:.85rem;margin-bottom:20px}
.card{background:rgba(255,255,255,.05);border:1px solid rgba(255,255,255,.08);border-radius:16px;padding:20px;margin-bottom:16px;width:100%;max-width:420px;backdrop-filter:blur(10px)}
.card h2{font-size:1rem;color:#a78bfa;margin-bottom:12px}
.status-row{display:flex;justify-content:space-between;padding:6px 0;font-size:.9rem;border-bottom:1px solid rgba(255,255,255,.05)}
.status-row:last-child{border:none}
.status-label{color:#888}
.status-val{color:#e0e0e0;font-weight:600}
.led-grid{display:grid;grid-template-columns:repeat(5,1fr);gap:10px}
.led-btn{aspect-ratio:1;border-radius:12px;border:2px solid rgba(255,255,255,.1);background:rgba(255,255,255,.04);cursor:pointer;display:flex;flex-direction:column;align-items:center;justify-content:center;transition:all .25s;font-size:.75rem;color:#888}
.led-btn.on{background:rgba(99,102,241,.3);border-color:#6366f1;color:#a78bfa;box-shadow:0 0 20px rgba(99,102,241,.25)}
.led-btn:hover{transform:scale(1.05);border-color:#8b5cf6}
.led-dot{width:16px;height:16px;border-radius:50%;background:#333;margin-bottom:6px;transition:all .3s}
.led-btn.on .led-dot{background:#6366f1;box-shadow:0 0 12px #6366f1}
.btn-row{display:flex;gap:10px;margin-top:12px}
.btn{flex:1;padding:10px;border:none;border-radius:10px;font-size:.85rem;font-weight:600;cursor:pointer;transition:all .2s}
.btn-on{background:linear-gradient(135deg,#6366f1,#8b5cf6);color:#fff}
.btn-off{background:rgba(255,255,255,.08);color:#e0e0e0}
.btn:hover{transform:translateY(-1px);opacity:.9}
.ws-dot{display:inline-block;width:8px;height:8px;border-radius:50%;margin-right:6px}
.ws-dot.connected{background:#22c55e;box-shadow:0 0 6px #22c55e}
.ws-dot.disconnected{background:#ef4444}
#log{font-family:monospace;font-size:.75rem;color:#666;max-height:120px;overflow-y:auto;margin-top:8px;padding:8px;background:rgba(0,0,0,.3);border-radius:8px}
</style>
</head>
<body>
<h1>EdgeHax-S3</h1>
<p class="subtitle">WiFi LED Controller Dashboard</p>

<div class="card">
  <h2>Status</h2>
  <div class="status-row"><span class="status-label">Connection</span><span class="status-val" id="wsStatus"><span class="ws-dot disconnected"></span>Disconnected</span></div>
  <div class="status-row"><span class="status-label">Device Status</span><span class="status-val" id="devStatus">—</span></div>
  <div class="status-row"><span class="status-label">Uptime</span><span class="status-val" id="uptime">—</span></div>
  <div class="status-row"><span class="status-label">Tick</span><span class="status-val" id="tick">—</span></div>
</div>

<div class="card">
  <h2>LED Control</h2>
  <div class="led-grid" id="ledGrid"></div>
  <div class="btn-row">
    <button class="btn btn-on" onclick="sendCmd(3)">All ON</button>
    <button class="btn btn-off" onclick="sendCmd(4)">All OFF</button>
  </div>
</div>

<div class="card">
  <h2>Blink Feedback</h2>
  <div class="btn-row">
    <button class="btn btn-on" onclick="sendBlink(1)">Enable</button>
    <button class="btn btn-off" onclick="sendBlink(0)">Disable</button>
    <button class="btn btn-off" onclick="sendBlink(2)">Toggle</button>
  </div>
</div>

<div class="card">
  <h2>Log</h2>
  <div id="log"></div>
</div>

<script>
const API=window.location.origin;
let ws;
const ledGrid=document.getElementById('ledGrid');
const log=document.getElementById('log');

function addLog(msg){
  const d=document.createElement('div');
  d.textContent=new Date().toLocaleTimeString()+' '+msg;
  log.prepend(d);
  while(log.children.length>30)log.removeChild(log.lastChild);
}

function initLedGrid(){
  for(let i=0;i<5;i++){
    const b=document.createElement('button');
    b.className='led-btn';b.id='led'+i;
    b.innerHTML='<div class="led-dot"></div>LED '+i;
    b.onclick=()=>sendCmd(5,{index:i});
    ledGrid.appendChild(b);
  }
}

function updateLeds(states){
  states.forEach((on,i)=>{
    const b=document.getElementById('led'+i);
    if(b)b.className='led-btn'+(on?' on':'');
  });
}

async function sendCmd(cmd,extra={}){
  try{
    const body=JSON.stringify({cmd,...extra});
    const r=await fetch(API+'/api/command',{method:'POST',headers:{'Content-Type':'application/json'},body});
    const d=await r.json();
    if(d.leds)updateLeds(d.leds);
    document.getElementById('devStatus').textContent=d.status||'—';
    addLog('CMD 0x'+cmd.toString(16).padStart(2,'0')+' → '+d.status);
  }catch(e){addLog('ERR: '+e.message);}
}

async function sendBlink(cmd){
  try{
    const r=await fetch(API+'/api/blink',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({cmd})});
    const d=await r.json();
    addLog('Blink: '+(d.enabled?'enabled':'disabled'));
  }catch(e){addLog('ERR: '+e.message);}
}

function connectWS(){
  const host=window.location.hostname;
  ws=new WebSocket('ws://'+host+':81/');
  ws.onopen=()=>{
    document.getElementById('wsStatus').innerHTML='<span class="ws-dot connected"></span>Connected';
    addLog('WebSocket connected');
  };
  ws.onclose=()=>{
    document.getElementById('wsStatus').innerHTML='<span class="ws-dot disconnected"></span>Disconnected';
    addLog('WebSocket disconnected, retrying...');
    setTimeout(connectWS,3000);
  };
  ws.onmessage=(e)=>{
    try{
      const d=JSON.parse(e.data);
      if(d.tick!==undefined)document.getElementById('tick').textContent=d.tick;
      if(d.status)document.getElementById('devStatus').textContent=d.status;
      if(d.uptime)document.getElementById('uptime').textContent=Math.floor(d.uptime/1000)+'s';
      if(d.leds)updateLeds(d.leds);
    }catch(err){}
  };
}

async function fetchInitial(){
  try{
    const r=await fetch(API+'/api/leds');
    const d=await r.json();
    if(d.leds)updateLeds(d.leds.map(l=>l.on));
  }catch(e){}
  try{
    const r=await fetch(API+'/api/status');
    const d=await r.json();
    document.getElementById('devStatus').textContent=d.status||'—';
    document.getElementById('uptime').textContent=Math.floor((d.uptime||0)/1000)+'s';
  }catch(e){}
}

initLedGrid();
fetchInitial();
connectWS();
</script>
</body>
</html>
)rawliteral";

void handleDashboard() {
    server.send_P(200, "text/html", DASHBOARD_HTML);
}

// ─── WebSocket events ───────────────────────────────────────────────
void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED:
            clientConnected = true;
            updateStatus("connected");
            Serial.printf("[WS] Client #%u connected\n", num);
            break;
        case WStype_DISCONNECTED:
            clientConnected = (webSocket.connectedClients() > 0);
            if (!clientConnected) updateStatus("idle");
            Serial.printf("[WS] Client #%u disconnected\n", num);
            break;
        case WStype_TEXT: {
            // Accept commands via WebSocket too
            String msg = String((char*)payload);
            Serial.printf("[WS] Message: %s\n", msg.c_str());
            JsonDocument doc;
            if (!deserializeJson(doc, msg)) {
                if (doc["type"] == "command") {
                    uint8_t cmd = doc["cmd"] | 0;
                    String pl = doc["payload"] | "";
                    if (cmd == 0x05 && doc["index"].is<int>()) pl = String((int)doc["index"]);
                    else if (cmd == 0x06 && doc["index"].is<int>()) {
                        int st = doc["state"] | 0;
                        pl = String((int)doc["index"]) + "," + String(st);
                    }
                    handleCommand(cmd, pl);
                } else if (doc["type"] == "blink") {
                    handleBlinkControl(doc["cmd"] | 0);
                }
            }
            break;
        }
        default: break;
    }
}

// ─── WiFi initialization ────────────────────────────────────────────
void initWifi() {
    Serial.printf("[WIFI] Connecting to %s", wifi_ssid);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(DEVICE_NAME);
    WiFi.begin(wifi_ssid, wifi_password);

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 40) {
        delay(500);
        Serial.print(".");
        attempts++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\n[WIFI] Connected! IP: %s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println("\n[WIFI] Connection failed! Starting AP mode...");
        WiFi.mode(WIFI_AP);
        WiFi.softAP("EdgeHax-S3-Setup", "edgehax123");
        Serial.printf("[WIFI] AP started. IP: %s\n", WiFi.softAPIP().toString().c_str());
    }

    // mDNS
    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("http", "tcp", 80);
        MDNS.addService("ws", "tcp", 81);
        Serial.printf("[MDNS] http://%s.local\n", MDNS_HOSTNAME);
    }

    // HTTP routes
    server.on("/", HTTP_GET, handleDashboard);
    server.on("/api/status",  HTTP_GET,  handleGetStatus);
    server.on("/api/leds",    HTTP_GET,  handleGetLeds);
    server.on("/api/rw",      HTTP_POST, handlePostRw);
    server.on("/api/command", HTTP_POST, handlePostCommand);
    server.on("/api/blink",   HTTP_GET,  handleGetBlink);
    server.on("/api/blink",   HTTP_POST, handlePostBlink);
    // CORS preflight
    server.on("/api/status",  HTTP_OPTIONS, handleOptions);
    server.on("/api/leds",    HTTP_OPTIONS, handleOptions);
    server.on("/api/rw",      HTTP_OPTIONS, handleOptions);
    server.on("/api/command", HTTP_OPTIONS, handleOptions);
    server.on("/api/blink",   HTTP_OPTIONS, handleOptions);
    server.begin();
    Serial.println("[HTTP] Server started on port 80");

    // WebSocket
    webSocket.begin();
    webSocket.onEvent(webSocketEvent);
    Serial.println("[WS] Server started on port 81");
}

// ─── setup & loop ───────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\nESP32-S3 WiFi LED controller starting...");
    initLeds();
    initWifi();
    updateStatus("ready");
}

void loop() {
    server.handleClient();
    webSocket.loop();

    static unsigned long lastNotify = 0;
    static unsigned long lastAppPrint = 0;
    static uint32_t tickCounter = 0;
    unsigned long now = millis();

    if (clientConnected) {
        if (now - lastNotify >= notifyInterval) {
            lastNotify = now;
            blinkLed(getNotifyBlinkLed());
            notifyBlinkIndex = (notifyBlinkIndex + 1) % ledCount;

            JsonDocument doc;
            doc["tick"] = ++tickCounter;
            doc["status"] = statusValue;
            doc["uptime"] = millis();
            JsonArray arr = doc["leds"].to<JsonArray>();
            for (size_t i = 0; i < ledCount; ++i) arr.add(ledStates[i]);

            String msg;
            serializeJson(doc, msg);
            webSocket.broadcastTXT(msg);
            Serial.printf("[WS NTF] %s\n", msg.c_str());
        }
    } else {
        if (now - lastAppPrint >= 2000) {
            lastAppPrint = now;
            Serial.printf("[APP] Waiting for WiFi client... IP: %s\n", WiFi.localIP().toString().c_str());
        }
    }
}
