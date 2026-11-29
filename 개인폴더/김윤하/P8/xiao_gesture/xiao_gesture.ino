/*
  XIAO ESP32S3 Sense - 손 모양 인식 (Edge Impulse) -> I2C로 알려 주기
  -----------------------------------------------------------------
  카메라에 보이는 손 모양을 XIAO 안에서 인식하고, micro:bit가 I2C로 물어보면 결과를 알려 줘요.
  (WonderCam처럼 동작. micro:bit는 robot_hub.ts의 X 모드에서 읽어요)

  [준비]
   - Edge Impulse에서 받은 라이브러리(xiao_esp32s3_2_inferencing)를 Arduino 라이브러리 폴더에 설치
   - Arduino IDE: 보드 XIAO_ESP32S3, PSRAM "OPI PSRAM"

  [연결]  XIAO D4(SDA) -> 확장보드 I2C SDA (micro:bit P20)
          XIAO D5(SCL) -> 확장보드 I2C SCL (micro:bit P19)
          XIAO 5V -> 5V,  GND -> GND   (USB와 핀 전원을 동시에 쓰지 마세요)

  [웹 화면]  wifi_secret.h에 와이파이 이름/비밀번호를 넣고 올리면, 시리얼 모니터에 나온
             http://<XIAO IP> 를 같은 와이파이의 휴대폰/PC 브라우저로 열어요 (카메라 + 인식 결과)

  [I2C 응답]  주소 0x33, 4바이트:  A5  손모양번호  확신도(0~100)  순번
     손모양번호: 0 없음, 1 ✊ rock, 2 ✋ paper, 3 ✌ scissors, 4 👍 thumb, 5 ☝ one
*/
#include <xiao_esp32s3_2_inferencing.h>   // Edge Impulse에서 받은 라이브러리 이름
#include "edge-impulse-sdk/dsp/image/image.hpp"
#include "esp_camera.h"
#include "img_converters.h"
#include <Wire.h>
#include "web.h"                  // 와이파이 웹 화면 (wifi_secret.h에 와이파이 정보)

// ---- 설정 ----
#define I2C_ADDR      0x33
#define I2C_SDA       5               // XIAO D4
#define I2C_SCL       6               // XIAO D5
#define MIN_CONF      0.70f           // 이보다 확신이 낮으면 "없음"
#define SAME_NEEDED   2               // 같은 결과가 연속 이만큼 나와야 바꿈 (깜빡임 방지)

// 카메라: 640x480으로 찍어서 웹에는 그대로 보내고,
// FAST_MODE 1: 카메라를 학습 사진과 같은 320x240으로 찍어서 그대로 인식 (빠름, 웹 화질은 낮음)
// FAST_MODE 0: 640x480으로 찍고 인식할 때 절반으로 풀기 (웹 화질 좋음, 인식이 약 0.25초 느림)
#define FAST_MODE 1
#define FRAME_W 320                   // 인식에 쓰는 크기 (학습 사진과 같음)
#define FRAME_H 240
#if FAST_MODE
#define CAM_SIZE  FRAMESIZE_QVGA
#define INF_SCALE JPG_SCALE_NONE
#else
#define CAM_SIZE  FRAMESIZE_VGA
#define INF_SCALE JPG_SCALE_2X
#endif
#define JPEG_QUALITY 10               // 낮을수록 화질 좋음 (10~63). 영상이 끊기면 12~15로
#define FLIP_V   false
#define MIRROR_H false

// ---- XIAO ESP32S3 Sense 카메라 핀 ----
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  10
#define SIOD_GPIO_NUM  40
#define SIOC_GPIO_NUM  39
#define Y9_GPIO_NUM    48
#define Y8_GPIO_NUM    11
#define Y7_GPIO_NUM    12
#define Y6_GPIO_NUM    14
#define Y5_GPIO_NUM    16
#define Y4_GPIO_NUM    18
#define Y3_GPIO_NUM    17
#define Y2_GPIO_NUM    15
#define VSYNC_GPIO_NUM 38
#define HREF_GPIO_NUM  47
#define PCLK_GPIO_NUM  13

static uint8_t* rgb = nullptr;               // 320x240 RGB888 (B,G,R 순서, PSRAM)
static uint8_t* rgb565 = nullptr;            // 320x240 RGB565 (JPEG를 풀어 둔 것)
static int swap565 = -1;                     // RGB565 바이트 순서 (-1 = 아직 모름, 첫 사진으로 확인)
static uint8_t* testJpg = nullptr;           // 시험용: PC가 보낸 JPEG
static uint8_t* infJpg = nullptr;            // 인식할 최신 사진 (카메라 작업이 넘겨줌)
static volatile uint8_t reply[4] = {0xA5, 0, 0, 0};

// Edge Impulse 라벨 이름 -> 손모양번호
static uint8_t gestureId(const char* label) {
  if (!strcmp(label, "rock")) return 1;
  if (!strcmp(label, "paper")) return 2;
  if (!strcmp(label, "scissors")) return 3;
  if (!strcmp(label, "thumb")) return 4;
  if (!strcmp(label, "one")) return 5;
  return 0;                                  // none
}
static const char* NAMES[] = {"없음", "rock", "paper", "scissors", "thumb", "one"};

// micro:bit가 읽을 때
static void onI2CRequest() {
  uint8_t b[4];
  for (int i = 0; i < 4; i++) b[i] = reply[i];
  Wire.write(b, 4);
}

static int getData(size_t offset, size_t length, float* out) {
  size_t p = offset * 3;
  for (size_t i = 0; i < length; i++, p += 3) {
    // esp32-camera의 RGB888은 B,G,R 순서 -> R,G,B로
    out[i] = (rgb[p + 2] << 16) + (rgb[p + 1] << 8) + rgb[p];
  }
  return 0;
}

static bool cameraInit() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;
  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.sccb_i2c_port = 1;                       // 0번은 micro:bit와 통신(Wire)에 씀
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = CAM_SIZE;
  c.jpeg_quality = JPEG_QUALITY;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.fb_count = 2;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) return false;
  sensor_t* s = esp_camera_sensor_get();
  s->set_vflip(s, FLIP_V);
  s->set_hmirror(s, MIRROR_H);
  return true;
}

// JPEG를 RGB565로 풀고(scale: 원래 크기 / 절반) rgb(B,G,R)로 바꿈. 결과 크기는 320x240이어야 함
static bool decodeTo320(const uint8_t* jpg, size_t len, esp_jpeg_image_scale_t scale) {
  if (!jpg2rgb565_bounded(jpg, len, rgb565, FRAME_W * FRAME_H * 2, scale)) return false;
  if (swap565 < 0) {
    // 처음 한 번: 바이트 순서를 모르니 RGB888로도 풀어서 비교해 맞는 쪽을 고름
    int k = (scale == JPG_SCALE_2X) ? 2 : 1;              // 원래 사진은 k배 큼
    uint8_t* full = (uint8_t*)ps_malloc((size_t)FRAME_W * k * FRAME_H * k * 3);
    if (!full) return false;
    if (!fmt2rgb888(jpg, len, PIXFORMAT_JPEG, full)) {
      free(full);
      return false;
    }
    long err[2] = {0, 0};
    for (int y = 8; y < FRAME_H; y += 16) {
      for (int x = 8; x < FRAME_W; x += 16) {
        const uint8_t* q = rgb565 + (y * FRAME_W + x) * 2;
        const uint8_t* f = full + ((size_t)(y * k) * FRAME_W * k + x * k) * 3;   // B,G,R
        for (int sw = 0; sw < 2; sw++) {
          uint16_t c = sw ? (q[0] << 8 | q[1]) : (q[1] << 8 | q[0]);
          int r = (c >> 11) << 3, g = ((c >> 5) & 63) << 2, b = (c & 31) << 3;
          err[sw] += abs(r - f[2]) + abs(g - f[1]) + abs(b - f[0]);
        }
      }
    }
    free(full);
    swap565 = err[1] < err[0] ? 1 : 0;
    Serial.printf("# RGB565 byte order: %s (diff %ld / %ld)\n", swap565 ? "big-endian" : "little-endian", err[0], err[1]);
  }
  for (int i = 0; i < FRAME_W * FRAME_H; i++) {
    const uint8_t* q = rgb565 + i * 2;
    uint16_t c = swap565 ? (q[0] << 8 | q[1]) : (q[1] << 8 | q[0]);
    uint8_t* o = rgb + i * 3;
    o[2] = ((c >> 11) << 3) | (c >> 13);                 // R
    o[1] = (((c >> 5) & 63) << 2) | ((c >> 9) & 3);      // G
    o[0] = ((c & 31) << 3) | ((c >> 2) & 7);             // B
  }
  return true;
}

// rgb 버퍼(w x h)를 96x96으로 줄여서 분류. 가장 높은 라벨 번호를 돌려줌
static uint32_t cropMs = 0;
static int classifyRgb(int w, int h, float* conf, ei_impulse_result_t* result) {
  uint32_t c0 = millis();
  // 학습 때와 같이: 가운데를 정사각형으로 잘라 96x96으로 줄임 (Fit shortest axis)
  ei::image::processing::crop_and_interpolate_rgb888(
      rgb, w, h, rgb, EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);
  webSetInput(rgb);                          // 웹 /input 에서 확인용
  cropMs = millis() - c0;
  signal_t signal;
  signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
  signal.get_data = &getData;
  if (run_classifier(&signal, result, false) != EI_IMPULSE_OK) return -1;
  int best = 0;
  for (int i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    if (result->classification[i].value > result->classification[best].value) best = i;
  }
  *conf = result->classification[best].value;
  return best;
}

// 시험 모드: PC가 "JPG!" + 길이(4바이트) + JPEG(320x240)를 보내면 그 사진을 분류해서
// "TEST <라벨> <확신도>" 로 답함 (학습 사진으로 XIAO 코드가 맞는지 확인용)
static void serveTest() {
  static uint8_t hdr[8];
  static int got = 0;
  while (Serial.available() && got < 8) {
    uint8_t c = Serial.read();
    if (got < 4 && c != (uint8_t)"JPG!"[got]) { got = (c == 'J') ? 1 : 0; continue; }
    hdr[got++] = c;
  }
  if (got < 8) return;
  got = 0;
  uint32_t n = hdr[4] | (hdr[5] << 8) | (hdr[6] << 16) | ((uint32_t)hdr[7] << 24);
  if (n == 0 || n > 65536) return;
  size_t r = Serial.readBytes(testJpg, n);
  if (r != n) { Serial.println("TEST ERR short"); return; }
  if (!decodeTo320(testJpg, n, JPG_SCALE_NONE)) { Serial.println("TEST ERR decode"); return; }   // 시험 사진은 320x240
  float conf;
  ei_impulse_result_t result = {0};
  int best = classifyRgb(320, 240, &conf, &result);
  if (best < 0) { Serial.println("TEST ERR classify"); return; }
  Serial.printf("TEST %s %d\n", result.classification[best].label, (int)(conf * 100));
}

void setup() {
  Serial.setRxBufferSize(16384);
  Serial.setTimeout(2000);
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nXIAO 손 모양 인식 시작");

  rgb = (uint8_t*)ps_malloc(FRAME_W * FRAME_H * 3);
  rgb565 = (uint8_t*)ps_malloc(FRAME_W * FRAME_H * 2);
  testJpg = (uint8_t*)ps_malloc(65536);
  infJpg = (uint8_t*)ps_malloc(WEB_JPG_MAX);
  if (!rgb || !rgb565 || !testJpg || !infJpg || !cameraInit()) {
    Serial.println("카메라/메모리 시작 실패: PSRAM(OPI) 설정과 카메라 케이블을 확인하세요. 5초 뒤 재시작");
    delay(5000);
    ESP.restart();
  }

  Wire.onRequest(onI2CRequest);
  Wire.begin((uint8_t)I2C_ADDR, I2C_SDA, I2C_SCL, 100000);
  Serial.printf("I2C 주소 0x%02X 준비됨 (SDA=D4, SCL=D5)\n", I2C_ADDR);

  webBegin();
}

void loop() {
  static uint8_t shown = 0, candidate = 0, seq = 0;
  static int same = 0;

  if (Serial.available()) {                  // PC가 시험 사진을 보내는 중이면 그것부터
    serveTest();
    return;
  }

  // 카메라 작업(web.h)이 계속 찍고 있음 -> 그중 최신 사진을 받아서 인식
  if (inferPaused) {
    delay(50);
    return;
  }
  uint32_t t0 = millis();
  size_t len = webTakeLatest(infJpg);
  if (!len) {
    delay(5);
    return;
  }
  uint32_t t1 = millis();
  if (!decodeTo320(infJpg, len, INF_SCALE)) return;        // 320x240으로 풀기
  uint32_t t2 = millis();

  float conf;
  ei_impulse_result_t result = {0};
  int best = classifyRgb(FRAME_W, FRAME_H, &conf, &result);
  if (best < 0) return;
  uint8_t id = conf >= MIN_CONF ? gestureId(result.classification[best].label) : 0;

  // 같은 결과가 연속으로 나와야 바꿈
  if (id == candidate) same++;
  else {
    candidate = id;
    same = 1;
  }
  if (same >= SAME_NEEDED && id != shown) shown = id;

  reply[1] = shown;
  reply[2] = (uint8_t)(conf * 100);
  reply[3] = ++seq;                          // micro:bit가 XIAO가 살아 있는지 알 수 있게

  Serial.printf("%-8s %3d%%  -> %s  (%d ms)  [take %u, decode %u, crop %u, dsp %d, all %u ms]\n", result.classification[best].label,
                (int)(conf * 100), NAMES[shown], result.timing.classification,
                (unsigned)(t1 - t0), (unsigned)(t2 - t1), (unsigned)cropMs, result.timing.dsp, (unsigned)(millis() - t0));
  static const char* LABEL_OF[] = {"none", "rock", "paper", "scissors", "thumb", "one"};
  webSetResult(LABEL_OF[shown], result.classification[best].label, (int)(conf * 100),
               result.timing.classification, &result);
  webPrintAddress();
}
