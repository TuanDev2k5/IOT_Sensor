@echo off
setlocal
set "TASK_JDK=C:\Program Files\Android\jdk\jdk-8.0.302.8-hotspot\jdk8u302-b08"
if not "%~1"=="" set "TASK_JDK=%~1"
set "TASK_SRC=%~dp0app\src\main\java\vn\iot26\indoor"
set "TASK_OUT=%~dp0build\core-tests"
if not exist "%TASK_OUT%" mkdir "%TASK_OUT%"
"%TASK_JDK%\bin\javac.exe" -encoding UTF-8 -d "%TASK_OUT%" "%TASK_SRC%\BeaconFrame.java" "%TASK_SRC%\PositionEngine.java" "%TASK_SRC%\FingerprintEngine.java" "%TASK_SRC%\GasEndpoint.java" "%~dp0tests\CoreTest.java"
if errorlevel 1 exit /b 1
"%TASK_JDK%\bin\java.exe" -cp "%TASK_OUT%" vn.iot26.indoor.CoreTest
exit /b %errorlevel%
