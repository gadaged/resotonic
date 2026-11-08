@echo off
setlocal
rem Temporary baseline probe build: baseline_note.cpp + existing obj files.
set "PROJ=%~dp0.."
set "JUCE=%PROJ%\build\_deps\juce-src\modules"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

pushd "%~dp0"
set "CFLAGS=/nologo /EHsc /std:c++17 /O2 /MT /utf-8 /W3 /DTR_SQUASH_DIAG=1"
set "INC=/I "%~dp0." /I "%PROJ%\Source" /I "%JUCE%""
set "DEFS=/DTR_OFFLINE_TEST=1 /DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_core=1 /DJUCE_MODULE_AVAILABLE_juce_events=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_graphics=1 /DJUCE_MODULE_AVAILABLE_juce_data_structures=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_gui_basics=1 /DJUCE_MODULE_AVAILABLE_juce_gui_extra=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_basics=1 /DJUCE_MODULE_AVAILABLE_juce_audio_formats=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_processors=1 /DJUCE_MODULE_AVAILABLE_juce_audio_processors_headless=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_dsp=1"
set "DEFS=%DEFS% /DJUCE_USE_CURL=0 /DJUCE_WEB_BROWSER=0 /DJUCE_USE_FLAC=0 /DJUCE_USE_OGGVORBIS=0"

cl %CFLAGS% %INC% %DEFS% /c /Foobj\ baseline_note.cpp "%PROJ%\Source\DSP\Squash.cpp"
if errorlevel 1 goto :failed

cl %CFLAGS% %INC% %DEFS% ^
  /Febaseline_note.exe ^
  obj\baseline_note.obj obj\Squash.obj obj\ResonatorEngine.obj obj\BitCrush.obj ^
  obj\PitchFollow.obj obj\ToneFilter.obj obj\Parameters.obj obj\PresetManager.obj ^
  obj\PluginProcessor.obj ^
  obj\juce_core.obj obj\juce_core_CompilationTime.obj obj\juce_events.obj ^
  obj\juce_data_structures.obj obj\juce_graphics.obj obj\juce_graphics_Harfbuzz.obj ^
  obj\juce_graphics_Sheenbidi.obj obj\juce_gui_basics.obj obj\juce_gui_basics_2.obj ^
  obj\juce_gui_basics_3.obj obj\juce_gui_basics_4.obj obj\juce_gui_basics_5.obj ^
  obj\juce_gui_extra.obj ^
  "%JUCE%\juce_audio_basics\juce_audio_basics.cpp" ^
  "%JUCE%\juce_audio_formats\juce_audio_formats.cpp" ^
  "%JUCE%\juce_audio_processors_headless\juce_audio_processors_headless.cpp" ^
  "%JUCE%\juce_audio_processors\juce_audio_processors.cpp" ^
  "%JUCE%\juce_dsp\juce_dsp.cpp" ^
  /link user32.lib gdi32.lib winmm.lib ole32.lib oleaut32.lib uuid.lib ^
        ws2_32.lib shlwapi.lib shell32.lib advapi32.lib version.lib ^
        wininet.lib Imm32.lib Rpcrt4.lib comctl32.lib dwmapi.lib ^
        winspool.lib comdlg32.lib /STACK:16777216
if errorlevel 1 goto :failed

baseline_note.exe
exit /b %errorlevel%

:failed
popd
echo ERROR: baseline build failed
exit /b 1
