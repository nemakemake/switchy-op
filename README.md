<h1 align="center">switchy-op</h1>
<p align="center"><strong>Пульт управления мобильным роботом для Nintendo Switch</strong></p>
<p align="center">
  <a href="guides/switch-install.md">Установка</a> ·
  <a href="docs/switch-ui.md">Интерфейс</a> ·
  <a href="docs/video.md">Видео</a> ·
  <a href="guides/gazebo-quickstart.md">ROS 2 и Gazebo</a> ·
  <a href="docs/protocol.md">Протокол</a>
</p>

![Запуск switchy-op, выбор робота, инструменты, телеметрия и смена тем](assets/ui/switchy-op.gif)

*Кадры нативного интерфейса отрисованы на ПК с демонстрационными данными. На консоли используется системный шрифт.*

Выберите робота в локальной сети и управляйте им с Joy-Con. На экране видны скорость, курс, заряд и качество связи. Для камеры есть экспериментальная поддержка H.264 по RTSP. Начать можно без робота — со встроенной проверки контроллера или симулятора на ПК.

## Первый запуск на Switch

Вам понадобятся консоль с настроенным homebrew и [uv](https://docs.astral.sh/uv/). Для сборки установите [devkitPro с поддержкой Switch](guides/switch-install.md#повторная-сборка), включая `switch-ffmpeg` и `switch-freetype`. Выполните из корня проекта

```bash
make -C native/switch -j4
uv run python tools/package_switch.py
```

1. Распакуйте папку `switch` из архива `dist/switchy-op-<версия>-switch.zip` в корень SD-карты. При обновлении замените только `switch/switchy-op/switchy-op.nro`, чтобы сохранить настройки.
2. Запустите приложение через hbmenu с полной памятью. В **Connections** нажмите **ZR → Tools → Controller test** и проверьте стики и кнопки.
3. Подключите ПК и Switch к одной доверенной сети. Запустите на ПК шлюз симулятора, заменив `YOUR_KEY` своим ключом.

```bash
uv run switchy-op gateway --host 0.0.0.0 --key YOUR_KEY
```

4. Откройте **Tools → Nearby robots**, выберите адрес ПК и нажмите **A** для ввода ключа. Если список пуст, нажмите **R → Check IP** и введите локальный IPv4-адрес ПК.
5. Вернитесь в **Connections** и нажмите **A** для подключения. При следующем запуске **Quick start** предложит последний успешный сеанс.

> [!IMPORTANT]
> По умолчанию движение требует живого видео. Для теста на симуляторе без камеры откройте **Tools → Video & link**, отключите камеру, нажмите **X** и подтвердите изменение. При этом пропадание картинки больше не блокирует движение.

## Три темы интерфейса

| Red | Night | Citrus |
|:---:|:---:|:---:|
| [![Светлое меню с красным выделением](assets/ui/switch-Red-menu.png)](assets/ui/switch-Red-menu.png) | [![Тёмное меню](assets/ui/switch-Night-menu.png)](assets/ui/switch-Night-menu.png) | [![Меню с оранжевым акцентом](assets/ui/switch-Citrus-menu.png)](assets/ui/switch-Citrus-menu.png) |

В меню нажмите **−** для смены темы. Выбор сохраняется после перезапуска. В **ZL → Settings** можно отдельно настроить заставку, анимацию, звуки и вибрацию Joy-Con.

## Инструменты и телеметрия

| Настройка на консоли | Связь во время поездки |
|:---:|:---:|
| [![Меню Tools](assets/ui/switch-Red-tools.png)](assets/ui/switch-Red-tools.png) | [![Телеметрия и графики TCP и UDP](assets/ui/switch-Night-graphs.png)](assets/ui/switch-Night-graphs.png) |
| [Назначайте кнопки](docs/switch-ui.md#назначение-кнопок) и [загружайте профили по Wi-Fi](docs/profile-sync.md). | [Следите за временем ответа TCP и пропусками UDP](docs/switch-ui.md#видео-и-графики) за последнюю минуту. |

### Управление в сеансе

| Кнопка в стандартном профиле | Действие |
|---|---|
| Удерживать **ZR** | Разрешить движение |
| Левый стик / правый стик | Вперёд и назад / поворот |
| **−** | Аварийная остановка |
| **L + R** | Завершить сеанс и вернуться к подключениям |
| **+** | Закрыть приложение |

## Демонстрация на ПК без Switch

Нужен [uv](https://docs.astral.sh/uv/); Python 3.14 он поставит сам.

```bash
uv sync
uv run switchy-op demo
```

Демонстрация поднимает шлюз с симулированным роботом и оператора, прогоняет сценарий и проверяет результат (11 проверок). Канал специально «плохой»: часть запросов теряется, часть дублируется.

```
[ 1.52s] link     chaos: duplicated action light
[ 1.52s] gateway  execute light=True
[ 1.52s] gateway  duplicate of action 1 (light): replaying answer
[ 7.28s] gateway  rejected arm_home: estop_active
[10.10s] gateway  link lost (no stream): stopping
[10.60s] check    PASS  robot stopped on its own
...
[11.82s] demo     11 of 11 checks passed
```

## Режимы

| Команда | Что делает |
|---|---|
| `switchy-op demo` | Сценарий со сбоями и самопроверкой |
| `switchy-op gateway` | Шлюз с симулятором на портах 7000 (TCP) и 7001 (UDP) |
| `switchy-op client` | Окно оператора: геймпад или клавиатура, HUD. Нужен `uv sync --extra ui` |

Клавиатура в окне оператора: W/S вперёд и назад, A/D поворот, Space «мёртвая рука» (без неё робот стоит), L свет, H гудок, X (удержание) манипулятор, M аварийная остановка, Esc выход. Геймпад читается как Xbox-раскладка SDL; у контроллеров Nintendo кнопки A/B и X/Y могут оказаться переставленными (таблица в `inputs.py`). С настоящим геймпадом этот путь не проверялся.

## Как устроено

Нативный клиент Switch поддерживает прототип H.264-видео с телеметрией и графиками:
[настройка видеопотока и ограничения](docs/video.md).
Профили управления можно [загружать с компьютера по Wi-Fi](docs/profile-sync.md).
При повторном запуске доступен [быстрый старт с последним профилем и адресом](docs/quick-start.md).

```
Контроллер → Раскладка (профиль) → Клиент ──── TCP (события) ──── Шлюз → Адаптер робота
 (оси, кнопки)  bindings.py         client.py   UDP (скорость)    gateway.py   backend.py
```

- [docs/protocol.md](docs/protocol.md): формат сообщений, надёжность, безопасность, потеря связи.
- `robots/sim.yaml`: что умеет робот (действия, пределы, блокировки). Новое действие добавляется здесь, клиент узнаёт о нём сам.
- `profiles/gamepad.yaml`: какая кнопка что делает.
- `src/switchy_op/backend.py`: интерфейс, который нужно реализовать для настоящего робота (например, поверх ROS 2). Для симулятора это `sim.py`.

## Разработка

```bash
uv run ruff check
uv run ruff format
uv run mypy
```

Автоматических тестов нет: проверкой служит `switchy-op demo`.
