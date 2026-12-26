windres app.rc -O coff -o app.res
g++ zerkalo.cpp app.res -o ..\Zerkalo.exe -O3 -s -static -mwindows -municode -DUNICODE -D_UNICODE -ldwmapi -lgdi32 -luser32 -lshell32 -lole32 -luuid -lgdiplus -lwinhttp -ladvapi32
