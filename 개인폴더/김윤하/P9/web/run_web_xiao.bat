@echo off
chcp 65001 > nul
rem ===== XIAO CCTV 영상으로 따라 하기 =====
rem PC가 XIAO와 같은 와이파이에 연결되어 있어야 합니다
rem 아래 XIAO= 뒤를 CCTV 화면 주소의 IP로 바꾸십시오
set XIAO=192.168.35.175
cd /d "%~dp0"
start "" http://localhost:8000
python web_server.py --camera %XIAO% %*
pause
