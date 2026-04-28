

#include <WiFi.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <ESPAsyncWebServer.h>
#include <BluetoothSerial.h> 

const char* ssid = "abhayhotspot";
const char* password = "abhay123";
const char* board1_host = "http://10.73.101.178";

AsyncWebServer server(80);
BluetoothSerial SerialBT;

//Signal Pins to Nano
const int UNLOCK_OUT_PIN = 14;
const int LOCKDOWN_OUT_PIN = 15;

//Supervisory State
String lastLabel = "Waiting";
float lastConfidence = 0.0;
int matchCount = 0;
int failureCount = 0;
bool lockdownActive = false;
unsigned long lockdownStartTime = 0;
const unsigned long LOCKDOWN_DURATION = 30000;
const int REQUIRED_MATCHES = 4;

String supervisoryMsg = "System Ready";

void setup() {
  Serial.begin(115200);
  SerialBT.begin("SecuritySupervisor"); //device name
  
  pinMode(UNLOCK_OUT_PIN, OUTPUT);
  digitalWrite(UNLOCK_OUT_PIN, LOW);
  pinMode(LOCKDOWN_OUT_PIN, OUTPUT);
  digitalWrite(LOCKDOWN_OUT_PIN, LOW);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  
  if (!MDNS.begin("supervisor")) Serial.println("MDNS Error");

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    String html = "<html><head><title>Security HQ</title>";
    html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
    html += "<style>";
    html += "body{font-family:'Outfit',sans-serif; background:#050505; color:#fff; margin:0; min-height:100vh; display:flex; flex-direction:column; align-items:center;}";
    html += ".glass{background:rgba(255,255,255,0.03); backdrop-filter:blur(15px); border:1px solid rgba(255,255,255,0.1); border-radius:20px; padding:30px; margin-top:50px; width:90%; max-width:600px; box-shadow:0 25px 50px rgba(0,0,0,0.5);}";
    html += "h1{background:linear-gradient(45deg, #00f2fe, #4facfe); -webkit-background-clip:text; -webkit-text-fill-color:transparent; margin-bottom:30px;}";
    html += ".stat-row{display:flex; justify-content:space-between; margin:15px 0; border-bottom:1px solid rgba(255,255,255,0.05); padding-bottom:10px;}";
    html += ".btn{background:#4facfe; border:none; padding:15px 30px; border-radius:10px; color:white; font-weight:bold; cursor:pointer; width:100%; margin-top:20px; transition:0.3s;}";
    html += ".btn:hover{background:#00f2fe; box-shadow:0 0 20px rgba(79,172,254,0.4);}";
    html += ".lockdown{color:#ff4d4d; font-weight:bold; animation:blink 1s infinite;}";
    html += "@keyframes blink{0%{opacity:1;} 50%{opacity:0.3;} 100%{opacity:1;}}";
    html += "</style></head><body>";
    html += "<div class='glass'><h1>Security Command</h1>";
    html += "<div class='stat-row'><span>Sensor Status</span><span id='label'>" + lastLabel + " (" + String(lastConfidence,1) + "%)</span></div>";
    html += "<div class='stat-row'><span>Verification</span><span>" + String(matchCount) + "/" + String(REQUIRED_MATCHES) + "</span></div>";
    if(lockdownActive) html += "<div class='lockdown'>SYSTEM IN LOCKDOWN</div>";
    html += "<div style='margin-top:20px; padding:15px; background:rgba(0,255,100,0.05); border-radius:10px; border-left:4px solid #00ff9d;'>" + supervisoryMsg + "</div>";
    html += "<button class='btn' onclick=\"fetch('/manual_unlock')\">ACTIVATE UNLOCK</button>";
    html += "</div>";
    html += "<script>setInterval(() => { location.reload(); }, 2000);</script>";
    html += "</body></html>";
    request->send(200, "text/html", html);
  });

  server.on("/manual_unlock", HTTP_GET, [](AsyncWebServerRequest *request){
    triggerUnlock();
    request->send(200, "text/plain", "OK");
  });

  server.begin();
}

void triggerUnlock() {
    if (lockdownActive) {
      Serial.println("!!! UNLOCK BLOCKED: System is in Lockdown");
      return;
    }
    Serial.println(">>> SIGNAL: Sending UNLOCK to Nano (Pin 14 HIGH)");
    supervisoryMsg = "Unlocking Door";
    digitalWrite(UNLOCK_OUT_PIN, HIGH);
    
    // Auto-relock timer logic on supervisor
    static TimerHandle_t xRelockTimer = xTimerCreate("Relock", pdMS_TO_TICKS(5000), pdFALSE, (void*)0, [](TimerHandle_t xTimer){
        Serial.println(">>> SIGNAL: Relocking (Pin 14 LOW)");
        digitalWrite(UNLOCK_OUT_PIN, LOW);
    });
    xTimerStart(xRelockTimer, 0);
}

void notifySensor(String msg) {
  HTTPClient http;
  http.setConnectTimeout(1000);
  http.begin(String(board1_host) + "/set_message?msg=" + msg);
  http.GET();
  http.end();
}

void loop() {
  if (SerialBT.available()) {
    char cmd = SerialBT.read();
    if (cmd == 'U' || cmd == 'u') triggerUnlock();
    else if (cmd == 'L' || cmd == 'l') { lockdownActive = true; lockdownStartTime = millis(); }
    else if (cmd == 'R' || cmd == 'r') { lockdownActive = false; }
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (lockdownActive) {
      digitalWrite(LOCKDOWN_OUT_PIN, HIGH);
      digitalWrite(UNLOCK_OUT_PIN, LOW);
      if (millis() - lockdownStartTime > LOCKDOWN_DURATION) {
        lockdownActive = false;
        supervisoryMsg = "Lockdown Lifted";
        digitalWrite(LOCKDOWN_OUT_PIN, LOW);
        notifySensor("System+Active");
        matchCount = 0; failureCount = 0;
      } else return delay(1000);
    }

    HTTPClient http;
    http.setTimeout(5000); // 5 second read timeout
    http.setConnectTimeout(3000); // 3 second connect timeout
    http.begin(String(board1_host) + "/status");
    int httpCode = http.GET();

    if (httpCode == 200) {
      String payload = http.getString();
      int lPos = payload.indexOf("\"label\":\"");
      if (lPos != -1) {
        int labelStart = lPos + 9;
        int labelEnd = payload.indexOf("\"", labelStart);
        lastLabel = payload.substring(labelStart, labelEnd);
      }
      int cPos = payload.indexOf("\"confidence\":");
      if (cPos != -1) {
        int confStart = cPos + 13;
        int confEnd = payload.indexOf(",", confStart);
        if (confEnd == -1) confEnd = payload.indexOf("}", confStart);
        lastConfidence = payload.substring(confStart, confEnd).toFloat();
      }

      if (lastLabel != "Unknown" && lastLabel != "Waiting..." && lastLabel != "Initializing..." && lastConfidence > 70.0) { 
        matchCount++; failureCount = 0;
        Serial.print(">>> [MATCH] Target: "); Serial.print(lastLabel); 
        Serial.print(" | Conf: "); Serial.print(lastConfidence);
        Serial.print("% | Progress: "); Serial.print(matchCount); Serial.print("/"); Serial.println(REQUIRED_MATCHES);
        
        if (matchCount >= REQUIRED_MATCHES) {
          triggerUnlock();
          notifySensor("Access+Granted:" + lastLabel);
          matchCount = 0; 
          delay(5000); // Keep unlocked for 5 seconds
        }
      } else if (lastLabel == "Unknown" && lastConfidence > 50.0) {
        matchCount = 0; 
        failureCount++;
        Serial.print(">>> [WARNING] Unknown Face | Fail Count: "); Serial.print(failureCount);
        Serial.print("/6 | Conf: "); Serial.print(lastConfidence); Serial.println("%");
        
        if (failureCount > 5) {
          Serial.println("!!! [ALARM] LOCKDOWN TRIGGERED");
          lockdownActive = true; 
          lockdownStartTime = millis();
          supervisoryMsg = "LOCKDOWN ACTIVE";
          notifySensor("LOCKDOWN_ACTIVE");
        }
      } else { 
        if (matchCount > 0) matchCount--; 
        Serial.print("."); // Heartbeat to show connection is working
      }
    } else {
      Serial.print("[NET] Error: "); Serial.print(httpCode);
      Serial.print(" | Host: "); Serial.println(board1_host);
      delay(1000);
    }
    http.end();
  } else {
    Serial.println("[WIFI] Disconnected!");
    WiFi.begin(ssid, password);
    delay(2000);
  }
  delay(1000); // Slower polling for maximum stability
}


