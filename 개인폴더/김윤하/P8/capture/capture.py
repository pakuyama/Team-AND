"""XIAO ESP32S3 학습용 사진 찍기

XIAO에 xiao_capture.ino를 올리고 USB로 꽂은 다음 실행:
    python capture.py              (XIAO 자동 검색)
    python capture.py --port COM4
인식 코드(xiao_gesture.ino)가 올라간 XIAO를 와이파이로 쓸 때 (코드를 바꿀 필요 없음):
    python capture.py --url 192.168.35.218
    (그동안 브라우저의 XIAO 웹 화면은 닫아 두세요)

화면 키:
    1 ✊ rock   2 ✋ paper   3 ✌ scissors   5 ☝ one   0 손 없음(none)   (👍 thumb는 뺐음)
    숫자 키      : 그 손 모양 고르기 (저장은 안 함)
    Space        : 연속 저장 시작 (0.3초마다, BURST장 찍으면 저절로 멈춤 -> 다른 손 모양으로 바꾸기)
    S            : 한 장 저장
    Q / Esc      : 끝내기
화면의 노란 네모 = 학습에 쓰이는 부분. 손이 이 안에 들어오게 찍으세요.
XIAO는 한 자리에 고정하고, 손 모양을 BURST장씩 번갈아 여러 바퀴 찍으세요.

사진은 dataset/<이름>/<이름>.0001.jpg 로 저장돼요.
Edge Impulse에 올릴 때 "Infer from filename"을 고르면 파일 이름 앞부분이 라벨이 돼요.
"""
import argparse
import os
import time

import cv2
import numpy as np
import serial
import serial.tools.list_ports

LABELS = {  # 키: (폴더/라벨 이름, 화면 표시)
    ord("1"): ("rock", "1 rock (fist)"),
    ord("2"): ("paper", "2 paper (open)"),
    ord("3"): ("scissors", "3 scissors (V)"),
    ord("5"): ("one", "5 one (index)"),
    ord("0"): ("none", "0 none (no hand)"),
}
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "dataset")
MAGIC = b"\xa5\x5aJP"
BURST = 10                                         # Space 한 번에 찍는 장수


def find_port():
    for p in serial.tools.list_ports.comports():
        if p.vid == 0x303A:                      # Espressif (XIAO ESP32S3)
            return p.device
    return None


def frames(ser):
    """XIAO가 보내는 JPEG를 하나씩 꺼냄"""
    buf = b""
    while True:
        buf += ser.read(65536)
        while True:
            i = buf.find(MAGIC)
            if i < 0:
                # 사진이 아닌 글자 줄(# 로 시작하는 알림)은 화면에 출력
                for line in buf.split(b"\n")[:-1]:
                    if line.startswith(b"#"):
                        print(line.decode(errors="replace").strip())
                buf = buf[-3:]
                break
            if len(buf) < i + 8:
                buf = buf[i:]
                break
            n = int.from_bytes(buf[i + 4:i + 8], "little")
            if n <= 0 or n > 500_000:              # 깨진 머리말 -> 건너뛰기
                buf = buf[i + 4:]
                continue
            if len(buf) < i + 8 + n:
                buf = buf[i:]
                break
            jpg = buf[i + 8:i + 8 + n]
            buf = buf[i + 8 + n:]
            if jpg[:2] == b"\xff\xd8":
                yield jpg


def url_frames(base):
    """와이파이: XIAO 웹의 /jpg 를 계속 받아서 학습 사진과 같은 320x240 JPEG로"""
    import urllib.request
    if not base.startswith("http"):
        base = "http://" + base
    while True:
        try:
            jpg = urllib.request.urlopen(base.rstrip("/") + "/jpg", timeout=3).read()
        except OSError as e:
            print("XIAO에 연결할 수 없어요:", e)
            time.sleep(1)
            continue
        img = cv2.imdecode(np.frombuffer(jpg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            continue
        if img.shape[1] != 320:
            img = cv2.resize(img, (320, 240), interpolation=cv2.INTER_AREA)
            jpg = cv2.imencode(".jpg", img, [cv2.IMWRITE_JPEG_QUALITY, 90])[1].tobytes()
        yield jpg
        time.sleep(0.05)


def count(label):
    d = os.path.join(DATA, label)
    return len([f for f in os.listdir(d) if f.endswith(".jpg")]) if os.path.isdir(d) else 0


def save(label, jpg):
    d = os.path.join(DATA, label)
    os.makedirs(d, exist_ok=True)
    n = count(label) + 1
    while os.path.exists(os.path.join(d, f"{label}.{n:04d}.jpg")):
        n += 1
    with open(os.path.join(d, f"{label}.{n:04d}.jpg"), "wb") as f:
        f.write(jpg)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", help="XIAO COM 포트 (생략하면 자동 검색)")
    ap.add_argument("--url", help="와이파이로 받기: XIAO IP (예: 192.168.35.218)")
    ap.add_argument("--out", default="dataset", help="저장할 폴더 (기본 dataset)")
    args = ap.parse_args()
    global DATA
    DATA = os.path.join(HERE, args.out)
    ser = None
    if args.url:
        source = url_frames(args.url)
        print(f"{args.url} 에서 받는 중. 창을 클릭한 다음 숫자 키로 고르고 Space로 찍으세요. (Q: 끝내기)")
    else:
        port = args.port or find_port()
        if not port:
            print("XIAO를 찾을 수 없어요. USB를 다시 꽂거나 --port COM4 처럼 지정하세요.")
            return
        ser = serial.Serial(port, 921600, timeout=0.05)
        ser.dtr = True                             # XIAO에게 'PC 프로그램이 열렸음'을 알림
        source = frames(ser)
        print(f"{port} 연결됨. 창을 클릭한 다음 숫자 키로 고르고 Space로 찍으세요. (Q: 끝내기)")

    current = ord("1")
    auto = 0                                       # 연속 저장 남은 장수
    last_save = 0.0
    t0, n, fps = time.time(), 0, 0.0
    for jpg in source:
        img = cv2.imdecode(np.frombuffer(jpg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            continue
        n += 1
        if time.time() - t0 >= 1:
            fps, t0, n = n / (time.time() - t0), time.time(), 0

        label, title = LABELS[current]
        if auto and time.time() - last_save >= 0.3:
            save(label, jpg)
            last_save = time.time()
            auto -= 1

        view = cv2.resize(img, (img.shape[1] * 2, img.shape[0] * 2), interpolation=cv2.INTER_NEAREST)
        h, w = view.shape[:2]
        side = min(h, w)                           # 학습에 쓰이는 가운데 정사각형
        cv2.rectangle(view, ((w - side) // 2, (h - side) // 2), ((w + side) // 2 - 1, (h + side) // 2 - 1),
                      (0, 220, 255), 2)
        color = (0, 0, 255) if auto else (0, 200, 0)
        cv2.putText(view, f"{title}  {f'REC {auto}' if auto else '(Space)'}", (10, 30),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.8, color, 2)
        counts = "  ".join(f"{v[0]}:{count(v[0])}" for v in LABELS.values())
        cv2.putText(view, counts, (10, view.shape[0] - 15), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (255, 255, 255), 1)
        cv2.putText(view, f"{fps:.0f} fps", (view.shape[1] - 90, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (255, 255, 255), 1)
        cv2.imshow("XIAO capture", view)

        k = cv2.waitKey(1) & 0xFF
        if k in (ord("q"), 27):
            break
        if k in LABELS:
            current = k
            auto = 0
        elif k == ord(" "):
            auto = 0 if auto else BURST
            last_save = time.time()                # 누르자마자 찍지 않고 0.3초 뒤부터
        elif k == ord("s"):
            save(label, jpg)
    if ser:
        ser.close()
    cv2.destroyAllWindows()
    print("저장한 사진:", {v[0]: count(v[0]) for v in LABELS.values()})


if __name__ == "__main__":
    main()
