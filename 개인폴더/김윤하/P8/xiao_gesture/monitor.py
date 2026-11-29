"""XIAO 손 모양 인식 결과 보기 (xiao_gesture.ino가 올라간 XIAO를 USB로 꽂고 실행)
    python monitor.py            (자동 검색)
    python monitor.py --port COM4
끝내기: Ctrl+C
"""
import argparse
import serial
import serial.tools.list_ports

EMOJI = {"rock": "✊ 주먹", "paper": "✋ 보", "scissors": "✌ 가위", "thumb": "👍 좋아요", "one": "☝ 하나", "없음": "   없음"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    args = ap.parse_args()
    port = args.port or next((p.device for p in serial.tools.list_ports.comports() if p.vid == 0x303A), None)
    if not port:
        print("XIAO를 찾을 수 없어요.")
        return
    s = serial.Serial(port, 115200, timeout=1)
    print(f"{port} 연결됨. XIAO 카메라에 손을 보여 주세요. (끝내기: Ctrl+C)\n")
    print("  지금 보이는 것      확신도   ->  로봇에 보내는 손 모양")
    try:
        while True:
            line = s.readline().decode(errors="replace").strip()
            parts = line.split()
            # 예: "rock      92%  -> rock  (175 ms)"
            if len(parts) >= 4 and parts[2] == "->":
                now, conf, sent = parts[0], parts[1], parts[3]
                bar = "#" * (int(conf.rstrip("%")) // 5)
                print(f"  {EMOJI.get(now, now):<10} {conf:>5} {bar:<20} -> {EMOJI.get(sent, sent)}")
            elif line:
                print(" ", line)
    except KeyboardInterrupt:
        pass
    s.close()


if __name__ == "__main__":
    main()
