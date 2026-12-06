# LTech27

[English](README.md) · **Русский**

![Маскот LTech27 за чертёжным столом с объёмной моделью игрового уровня](docs/media/ltech27-banner.jpg)

LTech27 — игровой движок для Windows x64 на C++17 и daScript, вдохновлённый архитектурой LithTech. Игровые классы задают поведение предметов, оружия и врагов. Сервер ведёт симуляцию мира, а клиент принимает ввод, рисует сцену через Wicked Engine и воспроизводит звук. Одиночная игра использует тот же игровой хост, что и сетевая.

## Как устроен движок

| Подсистема | Что она делает |
| --- | --- |
| Игровой фреймворк | Карта размещает экземпляры по имени класса. Модули daScript описывают подбор, боезапас, урон и поведение врагов. Одни и те же классы можно использовать на разных картах. [Реестр классов](game/gameplay/common/catalog.das) · [Мир daScript](game/gameplay/world.das) |
| Сервер и физика | Выделенный сервер работает без окна и GPU. В тестовой комнате он считает физику Jolt с частотой 60 Гц, проверяет действия игроков и отправляет снимки мира по UDP с частотой 20 Гц. [Игровой хост](engine/room_host.cpp) · [Физика](engine/room_physics.cpp) · [Сетевой сервер](engine/lan_server.cpp) |
| Клиент | Преобразует клавиатуру и мышь в команды, по данным сервера обновляет объекты и HUD. В демо LibreQuake на стороне клиента также работают скрипты интерфейса и оружия в кадре. [Клиент комнаты](engine/client.cpp) · [Скрипты демо](engine/README.md#правка-демо-librequake-на-dascript) |
| Мир и стриминг | Манифест карты ссылается на подкарты с постоянными GUID. По команде daScript сервер асинхронно читает сегмент, добавляет его коллизии и сообщает клиентам, какую ревизию геометрии показать. [Формат BrushRoom](engine/editor/examples/BrushRoom.ltmap) · [Стриминг в рантайме](engine/submap_stream.cpp) |

В тестовой комнате два игрока могут одновременно нажать **E** на одном дробовике. Сервер выдаст оружие одному из них. Когда владелец выстрелит в огра, оба клиента увидят результат. В комнате с батареей и дверью можно изменить скорость двери в daScript прямо во время движения или восстановить из сохранения её положение, коллизию и инвентарь игрока. [Сценарий с дробовиком](engine/README.md#тестовая-комната-игрового-фреймворка) · [Скрипты предмета и двери](game/room/objects.das)

## Игры и примеры

- **LibreQuake** — готовое игровое демо. Первый уровень *Baseless Base Banter* доступен в одиночном режиме и кооперативе. Распакуйте архив и запустите `quake_client.exe`. [Скачать демо для Windows x64](https://github.com/hutler/LTech27/releases/download/v0.1.0/LTech27-LibreQuake-Windows-x64.zip) · [Управление и запуск сервера](engine/README.md#демо-librequake)
- **Foundry Arena** — кооперативная карта с волнами врагов и четырьмя видами оружия. Запускается из сборки движка командой `ltech_client.exe --arena`. [Правила и сетевой запуск](engine/README.md#foundry-arena)
- **BrushRoom** — пример стриминга мира. Когда игрок входит в триггер, daScript подгружает West. Оба клиента видят новый выступ, а сервер учитывает его при движении. [Как запустить на двух клиентах](engine/README.md#brushroom-в-игровом-рантайме)

## Редактор мира

Редактор на XnWidgets собирает мир из тех же файлов карт, которые читает рантайм. Brush Tool работает отдельным C++-плагином. Потяните мышью по полу, чтобы создать бокс по сетке, затем потяните грань и посмотрите размеры в Inspector. В Hierarchy можно перенести несколько объектов между подкартами и отменить перенос одним Ctrl+Z. [Интерфейс плагинов](engine/editor/tool_api.h) · [Руководство по редактору](engine/README.md#редактор-мира-на-xnwidgets)

**[Скачать редактор с BrushRoom для Windows x64](https://github.com/hutler/LTech27/releases/download/v0.3.0/LTech27-Editor-BrushRoom-Windows-x64.zip)**. Распакуйте ZIP в папку с правом записи и запустите `ltech_xn_editor.exe`. Карта откроется автоматически. Для графики нужна видеокарта с DirectX 12. [Релиз v0.3.0 и контрольная сумма](https://github.com/hutler/LTech27/releases/tag/v0.3.0)

## Сборка из исходников

Понадобятся Visual Studio 2022 с инструментами C++ x64, Windows SDK и CMake 3.26 или новее. Git загружает Wicked Engine как подмодуль. При первой конфигурации CMake получает зависимости daScript и XnWidgets.

```powershell
git clone --recurse-submodules https://github.com/hutler/LTech27.git
cd LTech27
cmake -S engine -B build/win64 -G "Visual Studio 17 2022" -A x64 -DLTECH_XN_EDITOR=ON
cmake --build build/win64 --config Release --target ltech_client ltech_server ltech_xn_editor
.\build\win64\bin\Release\ltech_client.exe --gameplay-room
```

[Сборка, управление и тесты](engine/README.md) · [Выделенный сервер и LAN](engine/README.md#выделенный-сервер-и-lan) · [Конвертеры ресурсов](tools/quake_assets/README.md)

## Лицензия

Код LTech27 и собственные тестовые ресурсы проекта распространяются под MIT. Wicked Engine, XnWidgets, daScript и игровые материалы LibreQuake поставляются на условиях своих авторов. [Лицензия LTech27](LICENSE) · [Лицензии компонентов и титры](THIRD-PARTY-NOTICES.md)
