/*
  SMART CPR GLOVE - ESP32-C3 SuperMini
  Features:
  - FSR ADC reading and experimental signal-band alerts
  - Compression event counter (press/release detection)
  - OLED + separate LEDs + active buzzer
  - Local mobile dashboard served by ESP32
  - Live pressure graph, session analytics, alert history
  - JSON API: /api/data and /api/history

  EDUCATIONAL PROTOTYPE ONLY. Not a medical device and not suitable
  for guiding real CPR or making clinical decisions.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// Optional router connection. Leave SSID blank to use ESP32 hotspot.
const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";
const char* AP_SSID = "SmartCPR_Glove";
const char* AP_PASSWORD = "CPRglove123"; // Change before demonstration.

// ESP32-C3 SuperMini pin map; wire by GPIO number.
constexpr int FSR_PIN = 0;       // ADC1
constexpr int BLUE_LED = 1;
constexpr int GREEN_LED = 3;
constexpr int RED_LED = 4;
constexpr int BUZZER_PIN = 10;   // Active buzzer module input
constexpr int OLED_SDA = 6;
constexpr int OLED_SCL = 7;

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C

// EXPERIMENTAL PLACEHOLDERS ONLY. Calibrate on a test fixture.
constexpr int LOW_SIGNAL_LIMIT = 800;
constexpr int HIGH_SIGNAL_LIMIT = 2200;
constexpr int PRESS_START_LIMIT = 1000;
constexpr int RELEASE_LIMIT = 650;

constexpr unsigned long SENSOR_PERIOD_MS = 40;
constexpr unsigned long OLED_PERIOD_MS = 250;
constexpr unsigned long RELEASE_STABLE_MS = 120;
constexpr unsigned long BUZZER_TOGGLE_MS = 350;
constexpr size_t HISTORY_SIZE = 120;

WebServer server(80);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
bool oledReady = false;

enum SignalBand { BAND_LOW, BAND_NORMAL, BAND_HIGH };
int fsrRaw = 0;
SignalBand band = BAND_LOW;
String bandText = "LOW";
String alertText = "Waiting for sensor";
unsigned long compressionCount = 0;
unsigned long sessionStart = 0;
unsigned long lastCompressionAt = 0;
unsigned long lastSensorAt = 0;
unsigned long lastOledAt = 0;
unsigned long lastBuzzerAt = 0;
unsigned long releaseStartedAt = 0;
unsigned long highAlertCount = 0;
unsigned long lowAlertCount = 0;
unsigned long lastAlertAt = 0;
bool compressionActive = false;
bool buzzerOn = false;
bool sensorSeen = false;

struct Sample { unsigned long ms; int value; };
Sample history[HISTORY_SIZE];
size_t historyWrite = 0;
size_t historyCount = 0;
unsigned long sampleTotal = 0;
unsigned long sampleCount = 0;

const char DASHBOARD[] PROGMEM = R"HTML(
<!doctype html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#10243a">
<title>Smart CPR Glove | Live Monitor</title>
<style>
:root{font-family:system-ui,Arial,sans-serif;color:#172338;background:#f2f5f9}
*{box-sizing:border-box}body{margin:0;padding:16px}
main{max-width:1000px;margin:auto}
header,.card{background:#fff;border:1px solid #e4eaf1;border-radius:16px;padding:17px;margin-bottom:13px;box-shadow:0 3px 12px #14213d0b}
header{background:#10243a;color:white}
h1{font-size:22px;margin:0 0 5px}.sub{font-size:13px;opacity:.78}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
.metric{font-size:30px;font-weight:750;margin-top:7px;overflow-wrap:anywhere}
.label{font-size:12px;color:#65738a}.status{display:inline-block;border-radius:99px;padding:7px 11px;background:#eaf0f7;font-weight:700;font-size:13px}
.alert{border-left:5px solid #64748b}.alert.low{border-color:#2563eb}.alert.normal{border-color:#16a34a}.alert.high{border-color:#dc2626}
canvas{width:100%;height:190px;border:1px solid #e4eaf1;border-radius:10px}
.small{font-size:12px;color:#66758a;line-height:1.5}
button{border:0;border-radius:9px;padding:10px 14px;background:#173c60;color:white;font-weight:650}
.actions{display:flex;gap:8px;flex-wrap:wrap}.history{max-height:180px;overflow:auto;font-size:13px}
.history div{padding:7px 0;border-bottom:1px solid #edf0f4}
a{color:#b9ddff}
@media(min-width:650px){.grid{grid-template-columns:repeat(4,minmax(0,1fr))}}
</style></head><body><main>
<header><h1>SMART CPR GLOVE</h1><div class="sub">ESP32-C3 · Mobile monitoring dashboard · Educational prototype</div></header>
<section class="grid">
<div class="card"><div class="label">Raw FSR reading</div><div class="metric" id="raw">--</div><div class="small">ADC value (not force units)</div></div>
<div class="card"><div class="label">Detected compression events</div><div class="metric" id="count">0</div><div class="small">Press/release cycles</div></div>
<div class="card"><div class="label">Session duration</div><div class="metric" id="duration">00:00</div><div class="small">Since device start</div></div>
<div class="card"><div class="label">Average ADC reading</div><div class="metric" id="average">--</div><div class="small">Since device start</div></div>
</section>
<section class="card alert" id="alertCard"><div class="label">CURRENT ALERT / SENSOR BAND</div><div style="margin:8px 0"><span class="status" id="band">CONNECTING</span></div><strong id="alertText">Waiting for ESP32 data...</strong><div class="small" id="connection">Connecting...</div></section>
<section class="card"><strong>Live pressure-sensor graph</strong><p class="small">Recent raw ADC readings. This is not calibrated force or compression depth.</p><canvas id="plot" width="900" height="190"></canvas></section>
<section class="grid">
<div class="card"><div class="label">Low-signal samples</div><div class="metric" id="lowAlerts">0</div></div>
<div class="card"><div class="label">High-signal samples</div><div class="metric" id="highAlerts">0</div></div>
<div class="card"><div class="label">Last compression</div><div class="metric" style="font-size:19px" id="lastCompression">--</div></div>
<div class="card"><div class="label">Network / IP</div><div class="metric" style="font-size:15px" id="network">--</div></div>
</section>
<section class="card"><strong>Alert history</strong><div class="history" id="alerts"><div>No alerts received yet.</div></div></section>
<section class="card"><strong>Learning & instructions</strong>
<h3>How the prototype works</h3>
<p class="small">The FSR changes its electrical resistance when pressure is applied. A voltage-divider circuit converts that change into an analog voltage. The ESP32-C3 reads the ADC value, updates the display and indicators, and serves readings to this phone dashboard over Wi-Fi.</p>
<h3>How to connect</h3>
<ol class="small"><li>Power the ESP32-C3.</li><li>Connect your phone to the Wi-Fi name shown on the device label / README.</li><li>Open <b>http://192.168.4.1</b> in your phone browser.</li><li>Keep the phone on the same local network while monitoring.</li></ol>
<h3>Safety and limitations</h3>
<p class="small">This is a student demonstration prototype, not a medical device. Raw FSR values do not establish clinical force, compression depth, rate, recoil, or CPR quality. Do not use this system on a person or to guide real CPR. Demonstrate only on a suitable training fixture/manikin with instructor supervision. In an emergency, contact local emergency services and follow certified CPR training.</p>
<div class="actions"><button onclick="location.reload()">Refresh dashboard</button><button onclick="downloadCSV()">Download readings CSV</button></div>
</section>
<footer class="small" style="text-align:center;padding:10px">Smart CPR Glove · Echo Waves · Project learning resource</footer>
</main>
<script>
let samples=[],alerts=[],latest=null;
const $=id=>document.getElementById(id);
function fmt(ms){let s=Math.floor(ms/1000);return String(Math.floor(s/60)).padStart(2,'0')+':'+String(s%60).padStart(2,'0')}
function draw(){
 const c=$('plot'),x=c.getContext('2d'),w=c.width,h=c.height;
 x.clearRect(0,0,w,h);x.strokeStyle='#e7edf4';x.lineWidth=1;
 for(let i=1;i<5;i++){let y=i*h/5;x.beginPath();x.moveTo(0,y);x.lineTo(w,y);x.stroke()}
 if(samples.length<2)return;
 let max=4095;x.strokeStyle='#2563eb';x.lineWidth=2.5;x.beginPath();
 samples.forEach((v,i)=>{let px=i*w/(samples.length-1),py=h-8-(v/max)*(h-16);i?x.lineTo(px,py):x.moveTo(px,py)});x.stroke();
}
function addAlert(text){let t=new Date().toLocaleTimeString();alerts.unshift(t+' — '+text);alerts=alerts.slice(0,12);$('alerts').innerHTML=alerts.map(a=>'<div>'+a.replaceAll('<','&lt;')+'</div>').join('')}
async function refresh(){
 try{
  let r=await fetch('/api/data',{cache:'no-store'});let d=await r.json();latest=d;
  $('raw').textContent=d.raw;$('count').textContent=d.count;$('duration').textContent=fmt(d.uptime);
  $('average').textContent=d.average;$('band').textContent=d.band;$('alertText').textContent=d.alert;
  $('lowAlerts').textContent=d.lowSamples;$('highAlerts').textContent=d.highSamples;
  $('lastCompression').textContent=d.lastCompressionAgo<0?'--':fmt(d.lastCompressionAgo)+' ago';
  $('network').textContent=d.network+' / '+d.ip;$('connection').textContent='Device connected · Updated '+new Date().toLocaleTimeString();
  $('alertCard').className='card alert '+(d.band==='HIGH'?'high':d.band==='LOW'?'low':'normal');
  if(samples.length===0||samples[samples.length-1]!==d.raw)samples.push(d.raw);
  if(samples.length>100)samples.shift();draw();
  if(d.alertEvent){addAlert(d.alertEvent);fetch('/api/ack',{method:'POST'}).catch(()=>{});}
 }catch(e){$('band').textContent='OFFLINE';$('alertText').textContent='Connection lost. Check phone Wi-Fi and ESP32 power.';$('connection').textContent='No live data received.'}
}
async function downloadCSV(){
 let r=await fetch('/api/history');let d=await r.json();
 let rows=['elapsed_ms,raw_adc',...d.samples.map(s=>s.ms+','+s.raw)];
 let blob=new Blob([rows.join('\n')],{type:'text/csv'}),a=document.createElement('a');
 a.href=URL.createObjectURL(blob);a.download='smart_cpr_sensor_readings.csv';a.click();URL.revokeObjectURL(a.href);
}
refresh();setInterval(refresh,500);
</script></body></html>
)HTML";

void recordSample(unsigned long now, int value) {
  history[historyWrite] = {now - sessionStart, value};
  historyWrite = (historyWrite + 1) % HISTORY_SIZE;
  if (historyCount < HISTORY_SIZE) historyCount++;
  sampleTotal += value;
  sampleCount++;
}

void setBandAndOutputs() {
  if (fsrRaw < LOW_SIGNAL_LIMIT) {
    band = BAND_LOW; bandText = "LOW"; alertText = "Low sensor signal — check sensor contact";
    digitalWrite(BLUE_LED, HIGH); digitalWrite(GREEN_LED, LOW); digitalWrite(RED_LED, LOW);
  } else if (fsrRaw > HIGH_SIGNAL_LIMIT) {
    band = BAND_HIGH; bandText = "HIGH"; alertText = "High sensor signal — demonstration threshold exceeded";
    digitalWrite(BLUE_LED, LOW); digitalWrite(GREEN_LED, LOW); digitalWrite(RED_LED, HIGH);
  } else {
    band = BAND_NORMAL; bandText = "IN RANGE"; alertText = "Signal is within the configured demo band";
    digitalWrite(BLUE_LED, LOW); digitalWrite(GREEN_LED, HIGH); digitalWrite(RED_LED, LOW);
  }
}

void updateCounter(unsigned long now) {
  if (!compressionActive && fsrRaw >= PRESS_START_LIMIT) {
    compressionActive = true;
    compressionCount++;
    lastCompressionAt = now;
    releaseStartedAt = 0;
  }
  if (compressionActive && fsrRaw <= RELEASE_LIMIT) {
    if (releaseStartedAt == 0) releaseStartedAt = now;
    if (now - releaseStartedAt >= RELEASE_STABLE_MS) {
      compressionActive = false;
      releaseStartedAt = 0;
    }
  } else if (fsrRaw > RELEASE_LIMIT) {
    releaseStartedAt = 0;
  }
}

void updateBuzzer(unsigned long now) {
  if (band == BAND_HIGH) {
    if (now - lastBuzzerAt >= BUZZER_TOGGLE_MS) {
      buzzerOn = !buzzerOn;
      digitalWrite(BUZZER_PIN, buzzerOn ? HIGH : LOW);
      lastBuzzerAt = now;
    }
  } else {
    buzzerOn = false;
    digitalWrite(BUZZER_PIN, LOW);
  }
}

void updateOLED() {
  if (!oledReady) return;
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0,0); display.println("SMART CPR GLOVE");
  display.setCursor(0,14); display.print("FSR: "); display.println(fsrRaw);
  display.setCursor(0,27); display.print("Count: "); display.println(compressionCount);
  display.setCursor(0,40); display.print("Band: "); display.println(bandText);
  display.setCursor(0,53); display.println("Demo prototype only");
  display.display();
}

String currentIP() {
  return WiFi.getMode() == WIFI_AP ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}

void handleData() {
  String json = "{";
  json += "\"raw\":" + String(fsrRaw) + ",";
  json += "\"count\":" + String(compressionCount) + ",";
  json += "\"band\":\"" + bandText + "\",";
  json += "\"alert\":\"" + alertText + "\",";
  json += "\"uptime\":" + String(millis() - sessionStart) + ",";
  json += "\"average\":" + String(sampleCount ? sampleTotal / sampleCount : 0) + ",";
  json += "\"lowSamples\":" + String(lowAlertCount) + ",";
  json += "\"highSamples\":" + String(highAlertCount) + ",";
  json += "\"lastCompressionAgo\":" + String(lastCompressionAt ? (long)(millis() - lastCompressionAt) : -1) + ",";
  json += "\"network\":\"" + String(WiFi.getMode() == WIFI_AP ? "Hotspot" : "Wi-Fi") + "\",";
  json += "\"ip\":\"" + currentIP() + "\",";
  json += "\"alertEvent\":\"" + String(lastAlertAt ? alertText : "") + "\"";
  json += "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleHistory() {
  String json = "{\"samples\":[";
  for (size_t i = 0; i < historyCount; i++) {
    size_t idx = (historyWrite + HISTORY_SIZE - historyCount + i) % HISTORY_SIZE;
    if (i) json += ",";
    json += "{\"ms\":" + String(history[idx].ms) + ",\"raw\":" + String(history[idx].value) + "}";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void handleAck() {
  lastAlertAt = 0;
  server.send(200, "text/plain", "OK");
}

void startWiFi() {
  if (strlen(WIFI_SSID) > 0) {
    WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) delay(250);
    if (WiFi.status() == WL_CONNECTED) {
      Serial.print("Dashboard: http://"); Serial.println(WiFi.localIP()); return;
    }
  }
  WiFi.disconnect(true); delay(150); WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  Serial.print("Connect phone to "); Serial.println(AP_SSID);
  Serial.print("Password: "); Serial.println(AP_PASSWORD);
  Serial.print("Dashboard: http://"); Serial.println(WiFi.softAPIP());
}

void setup() {
  Serial.begin(115200); delay(400);
  pinMode(BLUE_LED,OUTPUT); pinMode(GREEN_LED,OUTPUT); pinMode(RED_LED,OUTPUT); pinMode(BUZZER_PIN,OUTPUT);
  digitalWrite(BLUE_LED,LOW); digitalWrite(GREEN_LED,LOW); digitalWrite(RED_LED,LOW); digitalWrite(BUZZER_PIN,LOW);
  analogReadResolution(12);
  analogSetPinAttenuation(FSR_PIN, ADC_11db);

  Wire.begin(OLED_SDA, OLED_SCL);
  oledReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS);
  if (!oledReady) Serial.println("OLED not detected at 0x3C; check wiring/address.");

  sessionStart = millis();
  startWiFi();

  server.on("/", HTTP_GET, [](){ server.send_P(200, "text/html", DASHBOARD); });
  server.on("/api/data", HTTP_GET, handleData);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/ack", HTTP_POST, handleAck);
  server.begin();
  Serial.println("HTTP server ready.");
}

void loop() {
  server.handleClient();
  unsigned long now = millis();
  if (now - lastSensorAt >= SENSOR_PERIOD_MS) {
    lastSensorAt = now;
    fsrRaw = analogRead(FSR_PIN);
    sensorSeen = true;
    recordSample(now, fsrRaw);
    setBandAndOutputs();
    updateCounter(now);
    updateBuzzer(now);
    if (band == BAND_LOW) lowAlertCount++;
    if (band == BAND_HIGH) highAlertCount++;
    Serial.printf("FSR=%d band=%s count=%lu\n", fsrRaw, bandText.c_str(), compressionCount);
  }
  if (now - lastOledAt >= OLED_PERIOD_MS) {
    lastOledAt = now;
    updateOLED();
  }
}
