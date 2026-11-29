# Resotonic 0.20.2 — внедрение и проверка

Архив подготовлен для рабочего дерева **0.20.1** из последнего `Source.zip`. В нём полный `Source/`, исходники и сценарии тестов, `CMakeLists.txt`, `VERSION`, обновлённые README и CHANGELOG и отдельный workflow macOS. Коды плагина, идентификаторы и порядок 53 параметров сохранены.

## Внедрение

1. В Git создай ветку от текущей рабочей ревизии 0.20.1. Если проект без Git, сохрани копию текущего дерева.
2. Извлеки ZIP во временную папку и скопируй его содержимое в корень репозитория с заменой одноимённых файлов. Включи скрытую папку `.github`. Файл `.github/workflows/release-macos.yml` добавляется рядом со штатным `ci.yml`. Файлы `LICENSE` и каталог `docs/` возьми из своего проекта.
3. Проверь `git status` и `git diff --check`. Собирай в отдельной папке, чтобы CMake пересоздал `BinaryData` из обновлённых XML. В `VERSION` уже стоит `0.20.2`. Если этот номер занят, обнови `VERSION`, README и CHANGELOG перед тегом.
4. Загрузочный тест лучше провести на копии DAW-сессии. VST3 по-прежнему имеет прежние коды, поэтому хост может заменить старую версию при сканировании.

## Сборка и автоматические тесты

Требуется CMake 3.22 или новее. При первой конфигурации CMake скачивает JUCE `8.0.17-security`. Для Windows установи Visual Studio 2022 с Desktop development with C++.

```powershell
cmake -S . -B build-0202 -A x64 -DBUILD_TESTING=ON -DRESOTONIC_COPY_PLUGIN=OFF
cmake --build build-0202 --config Release
ctest --test-dir build-0202 -C Release --output-on-failure
powershell -NoProfile -File tests/preset_check.ps1
```

На macOS с Xcode можно собрать Universal-версию.

```bash
cmake -S . -B build-macos -G Xcode \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' \
  -DBUILD_TESTING=ON -DRESOTONIC_COPY_PLUGIN=OFF
cmake --build build-macos --config Release
ctest --test-dir build-macos -C Release --output-on-failure
```

Сборки появятся в `<папка сборки>/Resotonic_artefacts/Release/`. В Windows там будут `VST3/Resotonic.vst3` и `Standalone/Resotonic.exe`. На Mac добавится `AU/Resotonic.component`, а Standalone будет в виде `Standalone/Resotonic.app`. Для проверки в хосте копируй целый bundle. Windows VST3 обычно ставится в `%LOCALAPPDATA%\Programs\Common\VST3`. На macOS копируй VST3 в `~/Library/Audio/Plug-Ins/VST3`, AU в `~/Library/Audio/Plug-Ins/Components`, затем пересканируй плагины.

CTest запускает штатные sine-тесты с фактическими ресурсами пресетов, проверку Note fallback и отдельные проверки регрессий. В Windows остался `tests\build_and_run.cmd` для автономного прогона со stub-ресурсами. Для него CMake сначала должен создать папку `build\_deps\juce-src`. Пресеты проверяй через CTest или PowerShell.

## Проверка в DAW

| Сценарий | Что проверить |
|---|---|
| Старое состояние с `Filter Type = Off` | Автоматизируй только `Filter On` и сравни рендеры с открытым и закрытым окном. Они должны совпасть. Ручной клик по включению впервые выбирает LP. У свежего экземпляра и фабричных пресетов тип уже выбран. |
| Типы фильтра | На 48 кГц подай тон 12 кГц и переключи LP → BP при частоте среза 1 кГц. Сигнал не должен кратковременно прыгать до входной амплитуды. `Air HP` на `Mix = 100%` даёт сильное подавление тона 100 Гц. |
| Sidechain и MIDI | Проверь mono+mono и stereo+stereo. Для `Follow = Audio` подай разные ноты в основной вход и sidechain. Для `Follow = MIDI` удержи E4 на двух MIDI-каналах и отпусти один. В `Sync = Note` попробуй ноту у конца блока. |
| Pitch Follow | Проверь A1 (55 Гц) на 44,1/48/96/192 кГц. Тон 11 560 Гц на 48 кГц не должен захватиться как A4. |
| Bypass и повторная подготовка | На 48 кГц проверь импульс до и во время bypass с PDC. Смести playhead или измени sample rate после громкого сигнала и проверь тишину сразу после перенастройки. |
| Спектр и автоматизация | В bypass меняй Harmonics и Spread, затем быстро возвращай обработку. Проверь, что прогноз отражает параметры и спектр возобновляет обновление на 192 кГц. |

Полезная проверка после сборки VST3 с установленным pluginval.

```text
pluginval --strictness-level 10 --skip-gui-tests --sample-rates 44100,48000,96000,192000 --block-sizes 16,64,512,1024 <путь-к-Resotonic.vst3>
```

На Mac вручную проверь AU после установки командой `auval -v aumf Rstn Gdgd`.

## macOS в GitHub Releases

1. После коммита запусти **Actions → macOS release bundles → Run workflow** на своей ветке с пустым `release_tag`. Workflow соберёт и проверит обе архитектуры. Скачай ZIP из **Artifacts** и проверь его на Mac.
2. Для релиза создай тег, совпадающий с `VERSION`, например `v0.20.2`. Запушенный тег запускает workflow. Когда GitHub Release для этого тега существует, workflow приложит ZIP. Если релиз появился позже, перезапусти job **Attach ZIP to the existing release** или запусти workflow вручную с `release_tag=v0.20.2`.
3. Workflow применяет ad-hoc подпись. Для публичного распространения с обычной проверкой Gatekeeper подпиши bundle сертификатом Developer ID и пройди нотарификацию Apple перед загрузкой финального ZIP. Для этого нужны учётные данные владельца проекта.

ZIP исходников содержит порт и рецепт сборки. Бинарные сборки macOS появятся после прогона на macOS runner.

## Проверка этого комплекта

- Linux / GCC, JUCE `8.0.17-security`, `MinSizeRel`: собраны VST3 и Standalone.
- CTest: 3 из 3 наборов прошли. В том числе 126 sine-проверок с реальными пресетами и 5 сценариев Note fallback.
- pluginval уровня 10: VST3 прошёл на 44,1/48/96/192 кГц с блоками 16/64/512/1024.
- Структура 40 пресетов, порядок 53 идентификаторов и YAML workflow проверены.
- Сборки Windows/Xcode, `auval`, установка и поведение в DAW требуют прогона на целевой ОС.
