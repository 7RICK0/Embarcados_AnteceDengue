@echo off
rem Liga o broker MQTT e o servidor do AnteceDengue e abre o dashboard no navegador.
rem Para desligar: rode parar.bat (ou feche as janelas "AnteceDengue" na barra de tarefas).
title AnteceDengue
set "ROOT=%~dp0..\..\"
set "MOSQ=%ProgramFiles%\mosquitto\mosquitto.exe"
echo Ligando o broker MQTT...
if exist "%MOSQ%" (
  rem Mosquitto instalado no PC (winget install EclipseFoundation.Mosquitto): IPv4 e IPv6 na porta 1883
  start "AnteceDengue - broker" /min "%MOSQ%" -c "%ROOT%applications\mosquitto\mosquitto-pc.conf"
) else (
  rem Sem Mosquitto: broker em Python (amqtt), instalado sozinho na primeira vez
  set "VENV=%ROOT%applications\.broker-venv"
  call :amqtt || goto erro
)
echo Ligando o servidor...
rem MQTT_HOST=::1: o servidor fala com o broker por IPv6; o painel atende em IPv4 e IPv6 (python main.py)
start "AnteceDengue - servidor" /min /D "%ROOT%applications\backend" cmd /c "set MQTT_HOST=::1&& python main.py"
timeout /t 5 /nobreak >nul
start "" http://127.0.0.1:8000
exit /b 0

:amqtt
set "VENV=%ROOT%applications\.broker-venv"
if not exist "%VENV%\Scripts\amqtt.exe" (
  echo Preparando o broker MQTT pela primeira vez, aguarde...
  python -m venv "%VENV%" || exit /b 1
  "%VENV%\Scripts\python.exe" -m pip install -q amqtt==0.12.2 || exit /b 1
)
start "AnteceDengue - broker" /min "%VENV%\Scripts\amqtt.exe" -c "%ROOT%applications\mosquitto\amqtt.yaml"
exit /b 0

:erro
echo Nao deu para preparar o broker. Confira se o Python esta instalado e se ha internet.
pause
