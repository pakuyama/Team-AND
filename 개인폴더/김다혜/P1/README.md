# P1 · 웹캠으로 손 따라 하기 (김다혜)

PC 웹캠으로 사람 손을 인식해서 Hiwonder uHand 로봇 손이 **손가락 5개 + 손목 회전**을 그대로 따라 해요. 실제 로봇에서 동작을 확인했어요.

```
웹캠 ─▶ PC (MediaPipe Hands) ─USB 시리얼─▶ micro:bit ─시리얼(P12/P8)─▶ uHand 확장보드 ─▶ 서보 6개
```

## 지금 쓰는 파일
| 파일 | 어디에 | 설명 |
|---|---|---|
| `pc/hand_tracker_v3.py` | PC | 손가락 5개 + 손목 비틀림 인식, 자동 보정 |
| `pc/requirements.txt` | PC | 필요한 파이썬 패키지 |
| `microbit/main_hiwonder.py` | micro:bit | PC에서 받은 각도를 uHand 보드 서보 명령으로 바꿔서 보냄 |

<details>
<summary>이전 버전 (기록용)</summary>

| 파일 | 설명 |
|---|---|
| `pc/hand_tracker.py` | 첫 버전 (손가락 5개, 고정 보정값) |
| `pc/hand_tracker_v2.py` | 엄지 인식 개선 + 자동 보정 (손목 없음) |
| `microbit/main.py` | 서보가 micro:bit 핀에 직접 연결된 경우용. **uHand 보드에서는 동작 안 함** |
</details>

## 실행 방법

### 1. micro:bit
1. [python.microbit.org](https://python.microbit.org)에 `microbit/main_hiwonder.py` 내용을 붙여넣어요.
2. **저장하기**로 `.hex` 파일을 받아서 `MICROBIT` 드라이브에 복사해요 (또는 **micro:bit로 전송**).
3. 화면에 체크(✓)가 뜨면 준비 완료. 보드 전원(어댑터) 연결, 스위치 ON.

### 2. PC (Python 3.9~3.12)
Anaconda를 쓴다면 전용 환경을 만드는 걸 추천해요 (다른 프로젝트 패키지와 충돌 방지).
```bash
conda create -n hand python=3.11 -y
conda activate hand
cd pc
pip install -r requirements.txt
python hand_tracker_v3.py --list           # micro:bit 포트 확인 (예: COM5)
python hand_tracker_v3.py --port COM5      # 실행
```
- 손을 보여 주고 **주먹↔펴기, 손목 좌우 비틀기를 3~4번** 하면 자동으로 보정돼요.
- 키: **R** = 보정 다시 하기(지금 자세가 손목 가운데), **ESC** = 종료
- `--no-serial` = 로봇 없이 인식만 테스트

## micro:bit 화면 보는 법
| 표시 | 뜻 |
|---|---|
| 체크(✓) | 실행 중 |
| 왼쪽 위 점 깜빡임 | PC 신호 받는 중 |
| 가운데 점 깜빡임 | 로봇에 명령 보내는 중 |

## 우리 로봇 보정값 (`main_hiwonder.py` 위쪽)
| 설정 | 값 | 뜻 |
|---|---|---|
| `REVERSE` | 엄지만 `True` | 엄지 방향이 반대 |
| `PULSE_MIN/MAX` | 엄지 800~2200, 나머지 900~2100 | 서보 펄스 범위 (엄지: 800=폄, 2200=접힘) |
| `WRIST_MIN/MAX` | 1000~2000 | 손목(6번 모터) 범위. 반대로 돌면 `WRIST_REVERSE = True` |

## 통신 형식
- **PC → micro:bit** (USB, 115200bps): `엄지,검지,중지,약지,소지,손목\n` (각 0~180, 0=접힘 / 180=폄, 손목 90=가운데). 손목 없이 5개만 보내도 돼요.
- **micro:bit → uHand 보드** (P12=TX, P8=RX, 115200bps): `55 55 [길이] 03 [개수] [시간L] [시간H] ([서보번호] [펄스L] [펄스H])…`
  - uHand 보드는 micro:bit 핀으로 서보를 직접 돌리지 않고, 보드 칩에 이 명령을 보내야 움직여요.

## 문제 해결
| 증상 | 해결 |
|---|---|
| `A module that was compiled using NumPy 1.x cannot be run in NumPy 2.x` | numpy 2.x 충돌이에요. 위처럼 전용 환경을 만들고 `requirements.txt`로 설치하세요 (`numpy<2`) |
| 웹캠은 켜지는데 로봇이 안 움직임 | micro:bit 왼쪽 위 점이 안 깜빡이면 `main_hiwonder.py`가 안 들어갔거나 포트가 틀린 것(`--list`로 확인). 둘 다 깜빡이는데 안 움직이면 보드 전원·스위치 확인 |
| `MICROBIT` 드라이브가 안 보임 | 충전 전용 케이블일 수 있어요. 데이터 케이블로 바꾸고 PC 본체에 직접 꽂기 |
| 특정 손가락이 반대로 움직임 | `main_hiwonder.py`의 `REVERSE`에서 그 손가락을 `True`로 |
| 엄지가 끝까지 안 접힘 | 실행 후 엄지를 끝까지 접었다 폈다 몇 번 하기 (자동 보정). 그래도 안 되면 `PULSE_MIN/MAX` 범위 확인 |
