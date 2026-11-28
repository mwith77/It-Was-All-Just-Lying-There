@echo off
setlocal
cd /d "%~dp0"

where cl.exe >nul 2>nul || (echo cl.exe not found - use the x64 Native Tools prompt & exit /b 1)
where rc.exe >nul 2>nul || (echo rc.exe not found & exit /b 1)

rem Resources
rc /nologo /i "The Last of Us - Part 1" /fo it_was_all_just_lying_there.res it_was_all_just_lying_there.rc
if errorlevel 1 (echo RC FAILED & exit /b 1)

rem DLL and map
cl /nologo /LD /O2 /EHsc /W4 /w14459 it_was_all_just_lying_there.cpp ^
   it_was_all_just_lying_there.res ^
   /link /OUT:it_was_all_just_lying_there.dll /MAP:it_was_all_just_lying_there.map
if errorlevel 1 (echo BUILD FAILED & exit /b 1)

del /q it_was_all_just_lying_there.obj it_was_all_just_lying_there.exp ^
       it_was_all_just_lying_there.lib it_was_all_just_lying_there.res 2>nul

echo.
echo Built it_was_all_just_lying_there.dll
exit /b 0
