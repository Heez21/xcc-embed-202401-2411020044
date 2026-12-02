@echo off
chcp 65001 >nul
setlocal
rem ============================================================
rem  DHT11_Web 上位机启动脚本（Windows 11 / Python 3.9+）
rem  用法：
rem    run_gateway.bat COM3           真实硬件，HTTP 端口 8765
rem    run_gateway.bat COM3 8766      真实硬件，HTTP 端口 8766
rem    run_gateway.bat --simulate     仅界面联调（非实板数据，不能用于验收）
rem    run_gateway.bat --list         只列出串口后退出
rem ============================================================

cd /d "%~dp0.."

rem 优先使用"已被 Windows 防火墙放行"的解释器（本机实测该 python 有入站规则），
rem 这样手机才能访问 8765；不存在时回退到 PATH 里的 python。
set "PYEXE=python"
if exist "D:\workbuddy\versions\5.12.1\resources\vendor\python\python.exe" (
    set "PYEXE=D:\workbuddy\versions\5.12.1\resources\vendor\python\python.exe"
)

if "%~1"=="" (
    echo 用法: run_gateway.bat COMx [http端口]
    echo       run_gateway.bat --list
    echo       run_gateway.bat --simulate
    exit /b 2
)

if "%~1"=="--list" (
    "%PYEXE%" host\web_gateway.py --list
    exit /b %errorlevel%
)

if "%~1"=="--simulate" (
    "%PYEXE%" host\web_gateway.py --simulate --http-port 8765
    exit /b %errorlevel%
)

set PORT=%1
set HPORT=8765
if not "%~2"=="" set HPORT=%2

echo 启动：串口 %PORT% @115200，HTTP 端口 %HPORT%
"%PYEXE%" host\web_gateway.py --port %PORT% --http-port %HPORT%
pause
