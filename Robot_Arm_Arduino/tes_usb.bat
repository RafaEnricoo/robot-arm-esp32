@echo off
cd /d "%~dp0"
echo Diagnosa koneksi ESP32 (tutup Serial Monitor / Arduino IDE dulu)
set /p P=Ketik port ESP32 (contoh COM7): 
python jembatan.py --tes --port %P%
pause
