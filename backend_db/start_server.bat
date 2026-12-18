@echo off
cd /d "%~dp0"
echo === KHOI DONG BACKEND CSDL VA DASHBOARD PHAN TICH (DO AN 2026) ===
echo Mo trinh duyet tai: http://127.0.0.1:8080
if exist "C:\ProgramData\miniconda3\python.exe" (
  "C:\ProgramData\miniconda3\python.exe" -X utf8 server.py
) else (
  python server.py
)
pause
