@echo off
setlocal
set CC=D:\W64\w64devkit\bin\gcc.exe
if not exist "%CC%" set CC=gcc

echo [1/2] Bien dich unit test giao thuc...
"%CC%" -Wall -Wextra -Werror -O2 test_protocol.c protocol.c node_json.c -o test_protocol.exe
if errorlevel 1 exit /b 1

echo [2/2] Bien dich PC Monitor GUI (C Win32 + WinHTTP)...
"%CC%" -Wall -Wextra -Werror -O2 -mwindows main_gui.c protocol.c node_json.c uart_win32.c sync_client.c -o pc_iot_monitor.exe -lwinhttp -lcomctl32 -lgdi32 -luser32 -lshell32
if errorlevel 1 exit /b 1

echo === BUILD THANH CONG: pc_iot_monitor.exe ===
endlocal
