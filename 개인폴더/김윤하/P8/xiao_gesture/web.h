// XIAO 웹 화면: 브라우저에서 http://<XIAO IP> 를 열면 카메라 영상 + 인식한 손 모양이 보여요.
//   http://<IP>/          웹 화면
//   http://<IP>/status    인식 결과 (JSON)
//   http://<IP>:81/stream 카메라 영상 (MJPEG, 계속 이어지는 영상)
//
// 카메라 작업(0번 코어)이 계속 찍어서 최신 사진을 보관 -> 웹 영상은 카메라 속도대로,
// 인식(Arduino loop, 1번 코어)은 끝날 때마다 그중 최신 사진을 가져가요.
#pragma once
#include <WiFi.h>
#include "esp_http_server.h"
#include "wifi_secret.h"          // WIFI_SSID, WIFI_PASS

#define WEB_JPG_MAX (160 * 1024)

static SemaphoreHandle_t webLock;
static uint8_t* webJpg = nullptr;           // 최신 사진 (PSRAM)
static size_t webJpgLen = 0;
static volatile uint32_t webFrameNo = 0;    // 사진이 바뀔 때마다 1씩 증가
static volatile float camFps = 0;
static volatile bool inferPaused = false;   // 웹 /pause 로 인식 잠깐 멈추기 (속도 확인용)
static char webStatus[420] = "{}";
#define INPUT_BYTES (96 * 96 * 3)
static uint8_t inputSnap[INPUT_BYTES];      // 모델이 마지막으로 본 96x96 사진 (B,G,R)

static const char WEB_PAGE[] = R"HTML(<!doctype html>
<html lang="ko"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>XIAO 손 모양 인식</title>
<style>
 :root{--bg:#111827;--card:#1f2937;--text:#e5e7eb;--sub:#9ca3af;--bar:#374151;--accent:#3b82f6}
 *{box-sizing:border-box} body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,sans-serif}
 main{max-width:720px;margin:auto;padding:16px}
 h1{font-size:18px;margin:0 0 12px;display:flex;justify-content:space-between;align-items:center}
 h1 small{font-size:13px;color:var(--sub);font-weight:400}
 .card{background:var(--card);border-radius:12px;padding:12px;margin-bottom:12px}
 img{width:100%;border-radius:8px;display:block;background:#000;aspect-ratio:4/3}
 .grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}
 @media (max-width:560px){.grid{grid-template-columns:1fr}}
 #big{font-size:56px;text-align:center;line-height:1.2}
 #name{text-align:center;font-size:20px;font-weight:600}
 #sub{text-align:center;color:var(--sub);font-size:13px;margin-top:4px}
 .row{display:flex;align-items:center;gap:8px;margin:6px 0;font-size:14px}
 .row span:first-child{width:84px} .bar{flex:1;height:10px;background:var(--bar);border-radius:5px;overflow:hidden}
 .bar i{display:block;height:100%;background:var(--accent);width:0}
 .row b{width:42px;text-align:right;font-weight:500}
 .row.top .bar i{background:#22c55e}
</style></head><body><main>
<h1>🤖 XIAO 손 모양 인식 <small id="fps"></small></h1>
<div class="card"><img id="cam" alt="카메라"></div>
<div class="grid">
 <div class="card"><div id="big">…</div><div id="name">연결 중</div><div id="sub"></div></div>
 <div class="card" id="probs"></div>
</div>
<script>
const NAMES={rock:"✊ 주먹",paper:"✋ 보",scissors:"✌ 가위",thumb:"👍 좋아요",one:"☝ 하나",none:"손 없음"};
const ICON={rock:"✊",paper:"✋",scissors:"✌",thumb:"👍",one:"☝",none:"·"};
const cam=document.getElementById("cam");
const streamUrl="http://"+location.hostname+":81/stream";
function startStream(){cam.src=streamUrl+"?"+Date.now()}
cam.onerror=()=>setTimeout(startStream,1000); startStream();
async function poll(){
 try{
  const s=await (await fetch("/status")).json();
  document.getElementById("big").textContent=ICON[s.shown]||"·";
  document.getElementById("name").textContent=NAMES[s.shown]||s.shown;
  document.getElementById("sub").textContent=`로봇에 보내는 손 모양 · 지금 보이는 것: ${NAMES[s.now]||s.now} ${s.conf}%`;
  document.getElementById("fps").textContent=`영상 ${s.camFps}fps · 인식 ${s.ms}ms`;
  const top=Object.entries(s.probs).sort((a,b)=>b[1]-a[1])[0][0];
  document.getElementById("probs").innerHTML=Object.entries(s.probs).map(([k,v])=>
   `<div class="row ${k===top?"top":""}"><span>${NAMES[k]||k}</span><div class="bar"><i style="width:${v}%"></i></div><b>${v}%</b></div>`).join("");
 }catch(e){document.getElementById("name").textContent="연결 끊김"}
 setTimeout(poll,300);
}
poll();
</script></main></body></html>)HTML";

// ---------------- 카메라 작업: 계속 찍어서 최신 사진 보관 ----------------
static void camTask(void*) {
  uint32_t t0 = millis(), n = 0;
  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    if (fb->len <= WEB_JPG_MAX) {
      xSemaphoreTake(webLock, portMAX_DELAY);
      memcpy(webJpg, fb->buf, fb->len);
      webJpgLen = fb->len;
      webFrameNo++;
      xSemaphoreGive(webLock);
    }
    esp_camera_fb_return(fb);
    n++;
    if (millis() - t0 >= 1000) {
      camFps = n * 1000.0f / (millis() - t0);
      t0 = millis();
      n = 0;
    }
  }
}

// 인식 루프에서 부름: 지난번 이후 새로 찍힌 최신 사진을 out에 복사 (없으면 0)
static size_t webTakeLatest(uint8_t* out) {
  static uint32_t lastNo = 0;
  size_t n = 0;
  xSemaphoreTake(webLock, portMAX_DELAY);
  if (webFrameNo != lastNo && webJpgLen) {
    memcpy(out, webJpg, webJpgLen);
    n = webJpgLen;
    lastNo = webFrameNo;
  }
  xSemaphoreGive(webLock);
  return n;
}

// 인식 루프에서 부름: 결과 저장
static void webSetResult(const char* shown, const char* now, int conf, int ms, ei_impulse_result_t* r) {
  char probs[220] = "";
  size_t o = 0;
  for (int i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    o += snprintf(probs + o, sizeof(probs) - o, "%s\"%s\":%d", i ? "," : "",
                  r->classification[i].label, (int)(r->classification[i].value * 100 + 0.5f));
  }
  xSemaphoreTake(webLock, portMAX_DELAY);
  snprintf(webStatus, sizeof(webStatus),
           "{\"shown\":\"%s\",\"now\":\"%s\",\"conf\":%d,\"ms\":%d,\"camFps\":%d,\"rssi\":%d,\"probs\":{%s}}",
           shown, now, conf, ms, (int)(camFps + 0.5f), (int)WiFi.RSSI(), probs);
  xSemaphoreGive(webLock);
}

// ---------------- 웹 서버 ----------------
static esp_err_t pageHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, WEB_PAGE, sizeof(WEB_PAGE) - 1);
}

// 인식 루프에서 부름: 모델에 들어간 96x96 사진 보관
static void webSetInput(const uint8_t* buf) {
  xSemaphoreTake(webLock, portMAX_DELAY);
  memcpy(inputSnap, buf, INPUT_BYTES);
  xSemaphoreGive(webLock);
}

// /input : 모델이 본 96x96 사진 (BMP, 확인용)
static esp_err_t inputHandler(httpd_req_t* req) {
  static uint8_t bmp[54 + INPUT_BYTES];
  const uint32_t size = sizeof(bmp);
  uint8_t h[54] = {'B', 'M', (uint8_t)size, (uint8_t)(size >> 8), (uint8_t)(size >> 16), 0, 0, 0, 0, 0, 54, 0, 0, 0,
                   40, 0, 0, 0, 96, 0, 0, 0, 96, 0, 0, 0, 1, 0, 24, 0};
  memcpy(bmp, h, 54);
  xSemaphoreTake(webLock, portMAX_DELAY);
  for (int y = 0; y < 96; y++) memcpy(bmp + 54 + (95 - y) * 96 * 3, inputSnap + y * 96 * 3, 96 * 3);  // BMP는 아래 줄부터
  xSemaphoreGive(webLock);
  httpd_resp_set_type(req, "image/bmp");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, (const char*)bmp, size);
}

// /jpg : 최근 카메라 사진 한 장 (영상을 뺏지 않고 확인할 때)
static esp_err_t jpgHandler(httpd_req_t* req) {
  static uint8_t* copy = (uint8_t*)ps_malloc(WEB_JPG_MAX);
  size_t n;
  xSemaphoreTake(webLock, portMAX_DELAY);
  n = webJpgLen;
  if (n) memcpy(copy, webJpg, n);
  xSemaphoreGive(webLock);
  if (!n) return httpd_resp_send_404(req);
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, (const char*)copy, n);
}

// /pause : 인식 멈추기/다시 하기 (영상 속도 확인용)
static esp_err_t pauseHandler(httpd_req_t* req) {
  inferPaused = !inferPaused;
  const char* msg = inferPaused ? "paused" : "running";
  return httpd_resp_send(req, msg, strlen(msg));
}

static esp_err_t statusHandler(httpd_req_t* req) {
  char buf[sizeof(webStatus)];
  xSemaphoreTake(webLock, portMAX_DELAY);
  strcpy(buf, webStatus);
  xSemaphoreGive(webLock);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, buf, strlen(buf));
}

// :81/stream  -> 새 사진이 찍힐 때마다 이어서 보냄 (MJPEG)
static esp_err_t streamHandler(httpd_req_t* req) {
  static uint8_t* copy = (uint8_t*)ps_malloc(WEB_JPG_MAX);
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  uint32_t lastNo = 0;
  char hdr[80];
  while (true) {
    size_t n = 0;
    xSemaphoreTake(webLock, portMAX_DELAY);
    if (webFrameNo != lastNo && webJpgLen) {
      memcpy(copy, webJpg, webJpgLen);
      n = webJpgLen;
      lastNo = webFrameNo;
    }
    xSemaphoreGive(webLock);
    if (!n) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    int h = snprintf(hdr, sizeof(hdr), "\r\n--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)n);
    if (httpd_resp_send_chunk(req, hdr, h) != ESP_OK) break;
    if (httpd_resp_send_chunk(req, (const char*)copy, n) != ESP_OK) break;   // 브라우저가 닫으면 끝
  }
  return ESP_OK;
}

// 와이파이 연결 + 카메라 작업 + 웹 서버 시작. 와이파이가 안 돼도 인식과 I2C는 계속 동작
static void webBegin() {
  webLock = xSemaphoreCreateMutex();
  webJpg = (uint8_t*)ps_malloc(WEB_JPG_MAX);
  xTaskCreatePinnedToCore(camTask, "cam", 4096, nullptr, 5, nullptr, 0);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("와이파이 연결 중");
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {
    delay(250);
    Serial.print(".");
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("\n와이파이 연결 실패 (이름/비밀번호, 2.4GHz 확인). 웹 없이 인식만 해요");
    // XIAO는 2.4GHz만 보이므로, 이름이 검색되면 2.4GHz가 맞고 비밀번호 문제
    WiFi.disconnect();                     // 연결 시도 중이면 검색이 실패하므로 잠깐 멈춤
    delay(100);
    int n = WiFi.scanNetworks();
    bool found = false;
    for (int i = 0; i < n; i++) {
      if (WiFi.SSID(i) == WIFI_SSID) {
        found = true;
        Serial.printf("# WIFISCAN found ch=%d rssi=%d (2.4GHz 맞음 -> 비밀번호 확인)\n", WiFi.channel(i), WiFi.RSSI(i));
      }
    }
    if (!found) Serial.printf("# WIFISCAN notfound (주변 %d개 중 없음 -> 5GHz이거나 이름이 다르거나 너무 멂)\n", n);
    WiFi.scanDelete();
    WiFi.begin(WIFI_SSID, WIFI_PASS);      // 나중에 와이파이가 켜지면 저절로 붙도록 계속 시도
  } else {
    Serial.printf("\n웹 화면: http://%s\n", WiFi.localIP().toString().c_str());
  }

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.core_id = 0;                         // 인식(Arduino loop)은 1번 코어
  httpd_handle_t web = NULL, stream = NULL;
  if (httpd_start(&web, &cfg) == ESP_OK) {
    httpd_uri_t u = {};
    u.method = HTTP_GET;
    u.uri = "/";        u.handler = pageHandler;   httpd_register_uri_handler(web, &u);
    u.uri = "/status";  u.handler = statusHandler; httpd_register_uri_handler(web, &u);
    u.uri = "/pause";   u.handler = pauseHandler;  httpd_register_uri_handler(web, &u);
    u.uri = "/input";   u.handler = inputHandler;  httpd_register_uri_handler(web, &u);
    u.uri = "/jpg";     u.handler = jpgHandler;    httpd_register_uri_handler(web, &u);
  }
  cfg.server_port = 81;                    // 영상은 따로 (영상 보내는 동안에도 /status가 응답하게)
  cfg.ctrl_port += 1;
  cfg.send_wait_timeout = 2;               // 브라우저를 닫으면 2초 안에 다음 사람에게 영상을 넘김
  cfg.lru_purge_enable = true;
  if (httpd_start(&stream, &cfg) == ESP_OK) {
    httpd_uri_t u = {};
    u.method = HTTP_GET;
    u.uri = "/stream";
    u.handler = streamHandler;
    httpd_register_uri_handler(stream, &u);
  }
}

// 시리얼 모니터에 주소를 가끔 다시 보여 줌
static void webPrintAddress() {
  static uint32_t next = 0;
  if (millis() < next) return;
  next = millis() + 10000;
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("# 웹 화면: http://%s  (영상 %.0ffps)\n", WiFi.localIP().toString().c_str(), camFps);
}
