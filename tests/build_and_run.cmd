@echo off
setlocal
rem Build and run the offline sine test with cl (MSVC).
rem Not part of the plugin CMake project on purpose (tests are standalone).
rem v0.6: also links the real TonalResonatorAudioProcessor (TR_OFFLINE_TEST
rem builds it without PluginEditor.h) plus the JUCE modules it needs.
rem Compiled in three cl passes (test/project, GUI-heavy JUCE modules, audio
rem modules + link) so each pass releases compiler heap before the next -
rem a single mega-invocation runs out of heap (C1060) on juce_graphics.
rem v0.8: /STACK:16M - the harness builds several full TonalResonatorAudioProcessor
rem instances on the main thread's stack (each embeds the Squash / PitchFollow /
rem Resonator engines); the 1 MB default reserve overflowed at startup.

set "PROJ=%~dp0.."
set "JUCE=%PROJ%\build\_deps\juce-src\modules"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

if not exist "%VSWHERE%" (
    echo ERROR: vswhere not found
    exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo ERROR: no Visual Studio with VC tools found
    exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo ERROR: vcvars64 failed
    exit /b 1
)

pushd "%~dp0"
if not exist obj mkdir obj

set "CFLAGS=/nologo /EHsc /std:c++17 /O2 /MT /utf-8 /W3"
set "INC=/I "%~dp0." /I "%PROJ%\Source" /I "%JUCE%""
set "DEFS=/DTR_OFFLINE_TEST=1"
set "DEFS=%DEFS% /DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_core=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_events=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_graphics=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_data_structures=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_gui_basics=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_gui_extra=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_basics=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_formats=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_processors=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_audio_processors_headless=1"
set "DEFS=%DEFS% /DJUCE_MODULE_AVAILABLE_juce_dsp=1"
set "DEFS=%DEFS% /DJUCE_USE_CURL=0 /DJUCE_WEB_BROWSER=0 /DJUCE_USE_FLAC=0 /DJUCE_USE_OGGVORBIS=0"

echo --- pass 1: project sources ---
cl %CFLAGS% %INC% %DEFS% /c /Foobj\ ^
  sine_test.cpp ^
  "%PROJ%\Source\DSP\Squash.cpp" ^
  "%PROJ%\Source\DSP\ResonatorEngine.cpp" ^
  "%PROJ%\Source\DSP\BitCrush.cpp" ^
  "%PROJ%\Source\DSP\PitchFollow.cpp" ^
  "%PROJ%\Source\DSP\ToneFilter.cpp" ^
  "%PROJ%\Source\Parameters.cpp" ^
  "%PROJ%\Source\Presets\PresetManager.cpp" ^
  "%PROJ%\Source\PluginProcessor.cpp"
if errorlevel 1 goto :failed

echo --- pass 2: JUCE core / graphics / GUI modules ---
cl %CFLAGS% %INC% %DEFS% /c /Foobj\ ^
  "%JUCE%\juce_core\juce_core.cpp" ^
  "%JUCE%\juce_core\juce_core_CompilationTime.cpp" ^
  "%JUCE%\juce_events\juce_events.cpp" ^
  "%JUCE%\juce_data_structures\juce_data_structures.cpp" ^
  "%JUCE%\juce_graphics\juce_graphics.cpp" ^
  "%JUCE%\juce_graphics\juce_graphics_Harfbuzz.cpp" ^
  "%JUCE%\juce_graphics\juce_graphics_Sheenbidi.c" ^
  "%JUCE%\juce_gui_basics\juce_gui_basics.cpp" ^
  "%JUCE%\juce_gui_basics\juce_gui_basics_2.cpp" ^
  "%JUCE%\juce_gui_basics\juce_gui_basics_3.cpp" ^
  "%JUCE%\juce_gui_basics\juce_gui_basics_4.cpp" ^
  "%JUCE%\juce_gui_basics\juce_gui_basics_5.cpp" ^
  "%JUCE%\juce_gui_extra\juce_gui_extra.cpp"
if errorlevel 1 goto :failed

echo --- pass 3: JUCE audio modules + link ---
cl %CFLAGS% %INC% %DEFS% ^
  /Fesine_test.exe ^
  obj\sine_test.obj obj\Squash.obj obj\ResonatorEngine.obj obj\BitCrush.obj ^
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

popd
"%~dp0sine_test.exe"
exit /b %errorlevel%

:failed
popd
echo ERROR: build failed
exit /b 1
