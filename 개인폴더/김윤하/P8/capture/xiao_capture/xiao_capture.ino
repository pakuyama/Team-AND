/*
  XIAO ESP32S3 Sense - 학습용 사진 보내기 (USB)
  ---------------------------------------------
  카메라 사진(JPEG)을 USB로 PC에 계속 보내요. PC에서 capture.py를 실행하면
  화면을 보면서 숫자 키로 손 모양별 사진을 저장할 수 있어요.

  [Arduino IDE 설정]
    보드: XIAO_ESP32S3   PSRAM: OPI PSRAM   USB CDC On Boot: Enabled

  [보내는 형식]  A5 5A 'J' 'P'  길이(4바이트, 작은 쪽 먼저)  JPEG 데이터
*/
#include "esp_camera.h"

// ---- 학습과 실제 인식에서 똑같이 써야 하는 설정 ----
#define FRAME_SIZE   FRAMESIZE_QVGA   // 320x240
#define JPEG_QUALITY 12
#define FLIP_V       false            // 영상이 위아래로 뒤집혀 보이면 true
#define MIRROR_H     false            // 좌우가 바뀌어 보이면 true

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

void setup() {
  Serial.setTxBufferSize(16384);
  Serial.begin(921600);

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
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAME_SIZE;
  c.jpeg_quality = JPEG_QUALITY;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.fb_count = psramFound() ? 2 : 1;
  c.grab_mode = CAMERA_GRAB_LATEST;

  if (esp_camera_init(&c) != ESP_OK) {
    while (true) {                        // PC 창에 이유가 보이게 계속 알림
      Serial.println("# 카메라 시작 실패: 카메라 케이블, PSRAM(OPI) 설정을 확인하세요");
      delay(1000);
    }
  }
  sensor_t* s = esp_camera_sensor_get();
  s->set_vflip(s, FLIP_V);
  s->set_hmirror(s, MIRROR_H);
}

void loop() {
  if (!Serial) {                          // PC 프로그램이 안 열려 있으면 쉬기
    delay(50);
    return;
  }
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    delay(10);
    return;
  }
  uint8_t hdr[8] = {0xA5, 0x5A, 'J', 'P',
                    (uint8_t)(fb->len), (uint8_t)(fb->len >> 8),
                    (uint8_t)(fb->len >> 16), (uint8_t)(fb->len >> 24)};
  Serial.write(hdr, 8);
  Serial.write(fb->buf, fb->len);
  esp_camera_fb_return(fb);
}
