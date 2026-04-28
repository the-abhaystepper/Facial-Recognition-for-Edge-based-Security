#include "esp_camera.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include "model_data.h"
#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/all_ops_resolver.h"
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "labels.h"
#include "img_converters.h"

// AI-Thinker Camera Pin Mapping
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

const char* ssid = "abhayhotspot";
const char* password = "abhay123";

AsyncWebServer server(80);

// TFLite Globals
tflite::ErrorReporter* error_reporter = nullptr;
const tflite::Model* model = nullptr;
tflite::MicroInterpreter* interpreter = nullptr;
TfLiteTensor* input = nullptr;
TfLiteTensor* output = nullptr;

const int kArenaSize = 128 * 1024; 
uint8_t* tensor_arena = NULL;

// Inference & Status Globals
String lastResult = "Initializing...";
float lastConfidence = 0.0;
int lastScores[kNumClasses] = {0};
String lastSupervisoryMessage = "System Active";

void setup_camera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_GRAYSCALE; 
  config.frame_size = FRAMESIZE_QVGA; 
  config.fb_count = 2; 

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed", err);
    return;
  }

  sensor_t * s = esp_camera_sensor_get();
}

void setup() {
  Serial.begin(115200);
  setup_camera();

  if (psramFound()) {
    tensor_arena = (uint8_t*)heap_caps_malloc(kArenaSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  } else {
    tensor_arena = (uint8_t*)heap_caps_malloc(kArenaSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }

  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;
  model = tflite::GetModel(g_model);
  static tflite::AllOpsResolver resolver;
  static tflite::MicroInterpreter static_interpreter(model, resolver, tensor_arena, kArenaSize, error_reporter);
  interpreter = &static_interpreter;
  interpreter->AllocateTensors();
  input = interpreter->input(0);
  output = interpreter->output(0);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  MDNS.begin("esp32");

  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request){
    String json = "{";
    json += "\"label\":\"" + lastResult + "\",";
    json += "\"message\":\"" + lastSupervisoryMessage + "\",";
    json += "\"confidence\":" + String(lastConfidence, 1) + ",";
    json += "\"box\":{\"x\":112,\"y\":72,\"w\":96,\"h\":96}"; // ROI Coordinates
    json += "}";
    request->send(200, "application/json", json);
  });

  server.on("/live", HTTP_GET, [](AsyncWebServerRequest *request){
    camera_fb_t * fb = esp_camera_fb_get();
    if (!fb) { request->send(500, "text/plain", "Camera failed"); return; }
    uint8_t * _jpg_buf = NULL;
    size_t _jpg_buf_len = 0;
    fmt2jpg(fb->buf, fb->len, fb->width, fb->height, PIXFORMAT_GRAYSCALE, 80, &_jpg_buf, &_jpg_buf_len);
    esp_camera_fb_return(fb);
    AsyncWebServerResponse *response = request->beginResponse(200, "image/jpeg", _jpg_buf, _jpg_buf_len);
    response->addHeader("Access-Control-Allow-Origin", "*");
    request->send(response);
    free(_jpg_buf);
  });

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    String html = "<html><head><title>EdgeVision AI</title>";
    html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
    html += "<style>";
    html += "body{font-family:'Segoe UI',Roboto,sans-serif; background:#0a0a0c; color:#fff; margin:0; display:flex; flex-direction:column; align-items:center; min-height:100vh;}";
    html += ".header{padding:20px; text-align:center; background:linear-gradient(90deg, #1a1a2e, #16213e); width:100%; box-shadow:0 10px 30px rgba(0,0,0,0.5);}";
    html += ".main{max-width:900px; width:95%; padding:40px 20px;}";
    html += ".feed-container{position:relative; width:100%; aspect-ratio:4/3; background:#000; border-radius:15px; overflow:hidden; box-shadow:0 0 40px rgba(0,255,100,0.1); border:1px solid #333;}";
    html += "#feed{width:100%; height:100%; object-fit:contain;}";
    html += "#overlay{position:absolute; top:0; left:0; width:100%; height:100%; pointer-events:none;}";
    html += ".stats-grid{display:grid; grid-template-columns:repeat(auto-fit, minmax(200px, 1fr)); gap:20px; margin-top:30px;}";
    html += ".card{background:rgba(255,255,255,0.05); backdrop-filter:blur(10px); padding:20px; border-radius:12px; border:1px solid rgba(255,255,255,0.1); transition:transform 0.3s;}";
    html += ".card:hover{transform:translateY(-5px); background:rgba(255,255,255,0.08);}";
    html += ".label{font-size:0.9em; color:#888; text-transform:uppercase; letter-spacing:1px;}";
    html += ".value{font-size:1.8em; font-weight:bold; margin-top:5px; color:#00ff9d;}";
    html += ".status-indicator{padding:10px 20px; border-radius:30px; background:#111; border:1px solid #333; margin-top:20px; color:#aaa; font-family:monospace;}";
    html += "#indicator-dot{display:inline-block; width:10px; height:10px; background:#00ff9d; border-radius:50%; margin-right:10px; box-shadow:0 0 10px #00ff9d;}";
    html += "</style></head><body>";
    html += "<div class='header'><h1>EdgeAI Supervisory System</h1></div>";
    html += "<div class='main'>";
    html += "<div class='feed-container'>";
    html += "<img id='feed' src='/live'>";
    html += "<canvas id='overlay'></canvas>";
    html += "</div>";
    html += "<div class='stats-grid'>";
    html += "<div class='card'><div class='label'>Identity</div><div id='label' class='value'>...</div></div>";
    html += "<div class='card'><div class='label'>Confidence</div><div id='conf' class='value'>0%</div></div>";
    html += "<div class='card'><div class='label'>System State</div><div id='state' class='value' style='font-size:1.2em;'>Initializing</div></div>";
    html += "</div>";
    html += "<div class='status-indicator'><span id='indicator-dot'></span><span id='log'>AI System Online</span></div>";
    html += "</div>";
    html += "<script>";
    html += "const feed = document.getElementById('feed');";
    html += "const canvas = document.getElementById('overlay');";
    html += "const ctx = canvas.getContext('2d');";
    html += "let lastBox = null;";
    html += "function updateOverlay() {";
    html += "  canvas.width = feed.clientWidth;";
    html += "  canvas.height = feed.clientHeight;";
    html += "  ctx.clearRect(0,0,canvas.width,canvas.height);";
    html += "  if(lastBox) {";
    html += "    const scaleX = canvas.width / 320; const scaleY = canvas.height / 240;";
    html += "    ctx.strokeStyle = '#00ff9d'; ctx.lineWidth = 3;";
    html += "    ctx.setLineDash([5, 5]);";
    html += "    ctx.strokeRect(lastBox.x * scaleX, lastBox.y * scaleY, lastBox.w * scaleX, lastBox.h * scaleY);";
    html += "    ctx.fillStyle = '#00ff9d'; ctx.font = '16px Monospace';";
    html += "    ctx.fillText('INFERENCE ROI', lastBox.x * scaleX, (lastBox.y * scaleY) - 10);";
    html += "  }";
    html += "}";
    html += "setInterval(async () => {";
    html += "  try { const r = await fetch('/status'); const d = await r.json();";
    html += "    document.getElementById('label').innerText = d.label;";
    html += "    document.getElementById('conf').innerText = d.confidence + '%';";
    html += "    document.getElementById('state').innerText = d.message;";
    html += "    lastBox = d.box;";
    html += "    updateOverlay();";
    html += "    feed.src = '/live?t=' + Date.now();";
    html += "  } catch(e) {}";
    html += "}, 300);";
    html += "window.onresize = updateOverlay;";
    html += "</script></body></html>";

    request->send(200, "text/html", html);
  });

  server.on("/set_message", HTTP_GET, [](AsyncWebServerRequest *request){
    if (request->hasParam("msg")) lastSupervisoryMessage = request->getParam("msg")->value();
    request->send(200, "text/plain", "OK");
  });

  server.begin();
  Serial.print("BOARD_STATUS: ONLINE | IP: "); Serial.println(WiFi.localIP());

  // Start AI Task on Core 0 with a much larger stack for TFLite
  xTaskCreatePinnedToCore([](void* p){
    Serial.println("SYSTEM_STATUS: AI Task Started on Core 0");
    while(1) {
      camera_fb_t * fb = esp_camera_fb_get();
      if (!fb) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }

      // ROI and Inference logic
      int start_x = (fb->width - 96) / 2;
      int start_y = (fb->height - 96) / 2;
      for (int y = 0; y < 96; y++) {
        for (int x = 0; x < 96; x++) {
          int fb_idx = (start_y + y) * fb->width + (start_x + x);
          input->data.int8[y * 96 + x] = (int8_t)((int)fb->buf[fb_idx] - 128);
        }
      }
      
      if (interpreter->Invoke() == kTfLiteOk) {
        int8_t* results = output->data.int8;
        float max_score = -128.0; int best_idx = 2; float sum_exp = 0.0;
        for(int i=0; i<kNumClasses; i++) { if ((float)results[i] > max_score) { max_score = (float)results[i]; best_idx = i; } }
        for(int i=0; i<kNumClasses; i++) sum_exp += expf(((float)results[i] - max_score) * 0.125f);
        
        lastConfidence = (expf(0) / sum_exp) * 100.0f;
        lastResult = kCategoryLabels[best_idx];
        Serial.printf("AI_DEBUG: [%s] Conf: %.1f%%\n", lastResult.c_str(), lastConfidence);
      }
      esp_camera_fb_return(fb);
      vTaskDelay(pdMS_TO_TICKS(50)); // Moderate delay for stability
    }
  }, "AITask", 20000, NULL, 1, NULL, 0); // Stack increased to 20000
}


void loop() {
  // Loop is now empty - WiFi and AsyncWebServer run in background on Core 1
  delay(1000);
  if (WiFi.status() != WL_CONNECTED) { ESP.restart(); }
}


