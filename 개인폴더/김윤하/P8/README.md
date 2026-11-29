# XIAO ESP32S3 손 모양 인식 (김윤하 P8)

[P7](../P7)까지는 PC 웹캠으로 손을 인식했습니다. P8에서는 **XIAO ESP32S3 Sense**를 납땜해서 카메라로 쓰고,
**XIAO 안에서 직접 손 모양을 인식**하도록 학습시켰습니다. 인식 결과는 I2C 선으로 로봇 손 micro:bit에 보냅니다.

```
XIAO 카메라 → XIAO 안에서 인식 (Edge Impulse 모델) ─ I2C 선 → micro:bit ② robot_hub → 서보 6개
     └ 와이파이 → XIAO 자체 웹 화면 (휴대폰으로 확인)
```

## 한 일
1. **Edge Impulse로 손 모양 학습**
   - 사진을 직접 찍어 학습시키고, 모델을 Arduino 라이브러리로 받아 XIAO에 넣었습니다.
   - 처음에는 ✊ ✋ ✌ 👍 ☝ 5가지였지만, **☝ 하나를 ✌ 가위·👍 좋아요와 자주 헷갈려서 👍 좋아요를 뺐습니다.**
   - 지금 인식하는 것: ✊ 주먹, ✋ 보, ✌ 가위, ☝ 하나, 손 없음
2. **학습용 사진 찍는 프로그램**(`capture/capture.py`)을 만들었습니다.
   - USB 또는 와이파이로 XIAO 카메라 화면을 받아 숫자 키로 손 모양을 고르고, Space로 10장씩 찍습니다.
3. **XIAO가 직접 띄우는 웹 화면**(`xiao_gesture/web.h`)을 만들었습니다.
   - 같은 와이파이에 연결된 휴대폰이나 PC로 카메라 영상, 인식 결과, 손 모양별 확률을 볼 수 있습니다.
4. **micro:bit에 X 모드를 추가했습니다** (`microbit/robot_hub.ts`).
   - 리모컨 EQ를 누를 때마다 수동(R) → 웹캠 따라 하기(♥) → **XIAO 따라 하기(X)** 순서로 바뀝니다.
5. **인식 속도를 높였습니다.** 자세한 내용은 아래와 같습니다.

## 발견한 문제와 수정
### 1. 학습 사진에서는 잘 맞히는데 실제 손은 못 맞힘
**원인**
- 카메라를 손에 들고 찍어서, 손 모양마다 **배경이 달랐습니다.**
- 그래서 모델이 손이 아니라 배경을 보고 답을 외웠습니다.

**수정**
- XIAO를 한 자리에 고정하고, 손 모양을 10장씩 번갈아 여러 바퀴 다시 찍었습니다.
- 카메라 위치를 옮긴 뒤에는 새 위치에서 사진을 더 찍었습니다.

### 2. XIAO와 학습 때의 사진 처리가 다름
**시험 방법**
- PC가 학습 사진을 USB로 XIAO에 보내면 XIAO가 인식 결과를 답하는 **시험 모드**를 만들었습니다.
- 이 모드로 XIAO 안의 처리가 학습 때와 같은지 확인했습니다.

**원인과 수정**
- 640×480 사진을 96×96으로 바로 줄이면 학습 때와 달라져 ✋ 보로 잘못 답했습니다.
- 학습 사진과 같은 320×240을 거쳐서 줄이도록 고쳤습니다.

### 3. 인식이 느림
XIAO가 직접 잰 시간입니다.
| 단계 | 수정 전 | 수정 후 |
|---|---|---|
| 사진 풀기 (JPEG → 픽셀) | 252 ms | **76 ms** |
| 한 번 인식하는 전체 시간 | 545 ms | **365 ms** |

**원인과 수정**
- 640×480 사진을 푸는 데 인식(180ms)보다 긴 시간이 걸렸습니다.
- 카메라를 학습 사진과 같은 320×240으로 찍도록 바꿨습니다.
- 웹 화질이 더 중요하면 `xiao_gesture.ino`의 `FAST_MODE`를 `0`으로 바꾸면 됩니다.

### 4. 데이터 늘리기(Data augmentation)를 켜면 오히려 정확도가 떨어짐
- 끈 상태에서 99.5%(float32), 켠 상태에서 86.8%(int8)가 나왔습니다.
- 사진 수가 적은 지금은 **끄고 학습했습니다.**

## 학습 결과 (학습 사진 160장을 XIAO에서 직접 시험)
| 손 모양 | 👍 있을 때 | 👍 뺀 뒤 |
|---|---|---|
| ☝ 하나 | 약 50% | **91%** |
| ✌ 가위 | 100% | 100% |
| ✋ 보 | 100% | 97% |
| ✊ 주먹 | 100% | 88% |
| 손 없음 | 100% | 100% |
| **전체** | 93% | **95%** |

## 남은 문제
**실제 손으로 하면 아직 ✌ 가위와 ☝ 하나를 헷갈립니다.**
- 학습 사진을 찍을 때와 옷(소매), 조명이 달라졌기 때문입니다.
- 앞으로 할 일은 다음과 같습니다.
  - 지금 환경에서 하나와 가위 사진을 더 찍습니다.
  - 모델을 MobileNetV2 0.35에서 0.5로 키워 다시 학습합니다.

## 폴더 구성
| 폴더 / 파일 | 내용 |
|---|---|
| `xiao_gesture/xiao_gesture.ino` | XIAO 인식 코드 (카메라, 인식, I2C, 시험 모드) |
| `xiao_gesture/web.h` | XIAO 웹 화면 (`/` 화면, `/status` 결과, `:81/stream` 영상) |
| `xiao_gesture/wifi_secret.example.h` | 와이파이 설정 예시 → `wifi_secret.h`로 복사해서 사용 |
| `xiao_gesture/monitor.py` | USB로 인식 결과를 보는 프로그램 |
| `capture/xiao_capture/xiao_capture.ino` | 학습 사진 찍기용 XIAO 코드 (USB) |
| `capture/capture.py` | 학습 사진 찍는 PC 프로그램 |
| `microbit/` | X 모드를 더한 `robot_hub.ts`(로봇 손), `pc_bridge.ts`(PC 쪽) |
| `web/` | P7 웹에 **🤖 XIAO 따라 하기** 버튼을 더한 버전 |

## 사용 방법
### 1. 사진 찍기
1. XIAO에 `capture/xiao_capture/xiao_capture.ino`를 올립니다 (보드 `XIAO_ESP32S3`, PSRAM `OPI PSRAM`).
2. **XIAO를 실제로 쓸 자리에 고정**하고 `python capture/capture.py`를 실행합니다.
   - 인식 코드가 올라간 XIAO를 와이파이로 쓸 때는 `python capture/capture.py --url <XIAO IP>`를 실행합니다.
3. 숫자 키(1 ✊, 2 ✋, 3 ✌, 5 ☝, 0 손 없음)로 손 모양을 고르고 **Space**를 눌러 10장씩 찍습니다.

### 2. Edge Impulse에서 학습
1. **Data acquisition**에서 사진을 올립니다. Label은 **Infer from filename**으로 합니다.
2. Impulse 설정
   - Image 96×96, **Fit shortest axis**
   - **Image** 블록: **Grayscale**
   - **Transfer Learning** 블록: MobileNetV2 96x96, **Data augmentation 끔**
3. **Deployment → Arduino library → Quantized (int8)**를 고르고 **Build**를 눌러 zip을 받습니다.

### 3. XIAO에 올리기
1. 받은 zip을 Arduino IDE에서 **라이브러리 포함하기 → .ZIP 라이브러리 추가**로 설치합니다.
2. `wifi_secret.example.h`를 `wifi_secret.h`로 복사하고 와이파이 이름과 비밀번호를 넣습니다.
   - XIAO는 **2.4GHz 와이파이만** 연결할 수 있습니다.
3. `xiao_gesture/xiao_gesture.ino`를 올립니다.
4. 시리얼 모니터에 나온 `웹 화면: http://...` 주소를 같은 와이파이에 연결된 휴대폰으로 엽니다.

### 4. 로봇 손과 연결
**배선** (XIAO → 확장보드 I2C 포트)
| XIAO | 확장보드 |
|---|---|
| D4 (SDA) | SDA (micro:bit P20) |
| D5 (SCL) | SCL (micro:bit P19) |
| 5V | 5V |
| GND | GND |

> USB 전원과 5V 핀 전원을 동시에 쓰지 마십시오.

**연결 순서**
1. micro:bit에 `microbit/` 코드를 MakeCode로 넣습니다.
2. 리모컨 **EQ**로 **X 모드**를 고릅니다.

**로봇 micro:bit 화면**
| 화면 | 뜻 |
|---|---|
| X | XIAO와 연결됨 |
| 1, 2, 3, 5 | 인식한 손 모양 (1 ✊, 2 ✋, 3 ✌, 5 ☝) |
| 😕 | XIAO가 응답하지 않음 |

**I2C 규칙**
- XIAO 주소는 0x33입니다.
- micro:bit가 4바이트를 읽습니다: `A5  손모양번호  확신도(0~100)  순번`
- 손모양번호: 0 없음, 1 ✊, 2 ✋, 3 ✌, 5 ☝ (4 👍는 뺐습니다)

> ⚠️ 학습 사진은 Edge Impulse 서버에 올라갑니다. 얼굴이 나오지 않게 손만 찍으십시오.
> 학습 사진과 Edge Impulse 모델 라이브러리는 용량이 커서 올리지 않았습니다.
