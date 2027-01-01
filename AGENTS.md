# Rive Code Generator

Консольный генератор на C++17 читает файлы `.riv` через подмодуль
`rive-runtime/`. В `src/main.cpp` находятся разбор аргументов CLI11, извлечение
метаданных и передача данных в Mustache. Заголовки обеих библиотек лежат в
`external/`. Перед правками проверь `git status --short --branch` и текущий коммит.

## Ветки и зависимости

| База | Что доступно | Исполняемый файл после release |
| --- | --- | --- |
| `main` на `1d1607c` | Один входной файл или каталог | `build/out/lib/release/rive_code_generator` |
| `origin/updated` на `ee048cb` | Несколько входов, `riv_name`, сортировка коллекций, новый скрипт сборки | `build/out/release/rive_code_generator` |
| `origin/feat/metadata-and-viewmodel-instances` на `8c26eec` | Продолжение `updated`, расширенные метаданные, TypeScript, имена экземпляров | `build/out/release/rive_code_generator` |
| `feat/integrated-runtime-and-font-metadata` | Официальный runtime со scripting, typed assets, manifest, text bindings | `build/out/release/rive_code_generator` |

Уточняй ревизию runtime по `git ls-tree HEAD rive-runtime`. На трёх исходных базах
это `1a9350e4`, `9522e2a2` и `8db902b5` соответственно. На integration-ветке —
официальный `b54941983daf40b74ab4645605c107b55e20054d` с HTTPS URL в `.gitmodules`.
Проверь доступ и адрес перед инициализацией.
Сначала проверь локальные изменения подмодуля. Для чистой копии из корня проекта
выполни команды ниже. При смене URL уже инициализированного подмодуля сначала
сверь локальную конфигурацию и при необходимости выполни `git submodule sync --recursive`.

```bash
git submodule update --init --recursive
git submodule status --recursive
git -C rive-runtime rev-parse HEAD
```

Сверь SHA с gitlink. Не используй `update --remote` для воспроизведения сборки.
Проверяй имя файла в дереве Git выбранной ревизии, например
`git -C rive-runtime ls-tree HEAD premake5_v2.lua premake5.lua`.
У трёх указанных gitlink есть `premake5_v2.lua`. У upstream `b5494198` есть
только `premake5.lua`. При обновлении согласуй gitlink, URL,
`build/premake5_code_generator.lua` и версию в JSON. Проверяй на свежих исходниках.

## Сборка и запуск

Используй Bash, Git, Make, Clang с поддержкой C++17 и доступ к источникам
зависимостей. Скрипт сам готовит Premake в `build/dependencies/`.
Для скриптов, шаблонов и эталонов нужен LF. Проверяй `git ls-files --eol`.
Для новой копии с LF можно клонировать с `git -c core.autocrlf=false clone …`.
Каждую команду запускай из корня проекта.

```bash
(cd build && ./build.sh release --with_rive_scripting)
(cd build && ./build.sh debug --with_rive_scripting)
(cd test && ./test.sh)
```

На integration-ветке распространяемые сборки включают scripting явно; полный
checkout submodule должен содержать `decoders/`. Для старых веток флаг не добавляй.
`run` собирает debug и вызывает `--help`. Для debug замени сегмент `release`
в таблице на `debug`. Не смешивай каталоги сборок разных ревизий. На `main`
`clean` удаляет весь `build/out/`, на двух следующих базах очищает выбранный
каталог. Не добавляй в Git выходные файлы или загруженные зависимости.

На интеграционной ветке команда `(cd examples && bash example.sh)` ищет сначала
release, затем debug и пишет в `examples/generated/`. Для проверки нескольких
входов TypeScript используй, например,

```bash
build/out/release/rive_code_generator -i samples/db_generator.riv -i samples/rating.riv \
  -t templates/ts_template.mustache -o examples/generated/rive-meta.d.ts
```

## Шаблоны и проверка изменений

- По умолчанию Dart берётся из `include/default_template.h`. При изменении общего
  поведения проверь также `templates/dart_template.mustache`. Ключ `-t` читает
  файл с диска. При ошибке чтения CLI возвращает код 1 и сохраняет прежний
  выходной файл. Для JSON укажи `-t templates/json_template.mustache`.
- Описывай новые ключи Mustache в `README.md`. Сохраняй стиль `RiveFileData`,
  `processRiveFile`, `riv_files`. Для C++ используй корневой `.clang-format`
  (четыре пробела, 80 колонок, скобки с новой строки, `Type* value`).
- `test/test.sh` сравнивает Help, All JSON и Rating Dart с `test/expected/`.
  Раннер также запускает `manifest.sh` и три проверки на Python 3
  (`text_bindings.py`, `asset_export.py`, `asset_policy.py`).
  Для Help важен путь запуска. В All JSON входят все `.riv` из `samples/`.
  CLI сортирует абсолютные пути после лексической нормализации. Rating Dart
  проверяет внешний шаблон. Встроенный Dart проверяй отдельным вызовом CLI.
  При наличии TypeScript, `vue` и `colord` запускай `(cd test && TSC=tsc ./test.sh)`
  для строгой проверки типов и коллизий. В наборах с коллизиями поле `metaKey`
  в `VueRiveFilesMeta` соответствует ключу `inputs[].key` манифеста.
  Manifest проверяй повторным вызовом с `--check`: он не должен ничего записывать.
- Инвентаризацию проверяй по `templates/asset_inventory.schema.json`. Для
  `--export-assets <dir>` используй новый каталог с поддержкой жёстких ссылок.
  Генератор отклоняет повторную запись ресурса и сочетание экспорта с `--check`.
  Для отдельной проверки выполни
  `python3 test/asset_export.py build/out/debug/rive_code_generator`.
  Сравнивай с исходными байтами из `FileAssetLoader`. Расширение
  `uniqueFilename` может расходиться с фактическим форматом.
- Читай результаты всех трёх тестов. Исходный раннер возвращал статус последнего.
  На `1d1607c` эталон JSON устарел, на `ee048cb` раннер ищет старый путь.
  При намеренной смене формата выполни `(cd test && ./test.sh --update-expected)`,
  проверь `git diff -- test/expected/` и повтори обычную проверку. Не принимай
  частичный вывод генератора после ошибки.
- При смене пути согласуй сборку, тесты, Help, примеры, Dockerfile и путь загрузки
  в `.github/workflows/build_rive_code_generator.yaml`. Для проверки артефакта
  используй Manual Tester Workflow. Release workflow публикует релиз.
- Шаблон GameFrame имеет собственный контракт массивов и типов VueRive.
  Обновление генератора и миграцию потребителей TypeScript проверяй раздельно.
  В PR укажи базу, SHA runtime, команды, результаты и пример изменений вывода.

## Проверка ресурсов и привязок

- `python3 tools/rive_policy.py --manifest test/expected/all.json` читает готовый
  JSON. Для отдельного прогона `python3 test/asset_policy.py` достаточно
  стандартной библиотеки Python 3. Сборка C++ для него не нужна.
- Сверяй правила с `schemas/asset-policy.schema.json`, примером
  `examples/asset-policy.json` и `schemas/binding-baseline.schema.json`.
  Для baseline используй ключ из `riveMeta`, последние два имени VM-пути и
  строковое представление `binding.assetId`. `fontAssetId` — индекс слота.
- Создавай снимок через `--write-baseline`. Для сравнения передавай `--baseline`.
  В CI сохраняй полный JSON через `--output` даже при нарушениях правил (код 1).
  При ошибке входных данных (код 2) прежние файлы должны сохраниться.
  Проверка политики выполняется отдельно от `--check` генератора.

## Локальные исследования

Для всех связанных worktree используй `.agents/` первой рабочей копии из
`git worktree list --porcelain -z` (первое поле `worktree`). Если первая запись
bare, выбери постоянный каталог проекта вне служебных данных Git. Начинай с
`.agents/README.md`, добавляй записи в `topics/<тема>/<имя>.md`, приложения
клади в соседний каталог `<имя>/`. Обновляй индекс и проверяй относительные
ссылки. Не коммить и не публикуй архив без отдельного поручения.
