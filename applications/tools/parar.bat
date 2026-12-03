@echo off
rem Desliga o broker e o servidor ligados pelo iniciar.bat.
taskkill /FI "WINDOWTITLE eq AnteceDengue - broker*" /T /F >nul 2>&1
taskkill /FI "WINDOWTITLE eq AnteceDengue - servidor*" /T /F >nul 2>&1
echo AnteceDengue desligado.
timeout /t 2 >nul
