# Steam P2P Tunnel 0.1.0

Консольный TCP-туннель для подключения друзей к локальному Minecraft Java Server через SteamNetworkingSockets. Публичный IP, проброс портов на роутере, моды и плагины Minecraft не требуются.

Это локальный тестовый прототип для Windows 10/11 x64 на AppID `480` (Spacewar), а не опубликованное приложение Steam.

## Быстрый запуск

На обоих компьютерах:

1. Распакуйте один и тот же Release-архив в отдельную директорию.
2. Убедитесь, что рядом с `steam-tunnel.exe` находятся `steam_api64.dll` и `steam_appid.txt`, содержащий только `480`.
3. Запустите Steam и войдите в разные Steam-аккаунты. Аккаунты Host и Client должны быть друзьями.
4. Откройте PowerShell в директории с приложением и выполните `./steam-tunnel.exe check-steam`.

На компьютере Host сначала запустите Minecraft Java Server, затем:

```powershell
./steam-tunnel.exe host
```

По умолчанию Host подключается к Minecraft Server по адресу `127.0.0.1:25565`. Приложение создаст Friends Only Lobby, выведет Lobby ID и попробует открыть диалог приглашения Steam Overlay.

На компьютере каждого Client заранее запустите:

```powershell
./steam-tunnel.exe client
```

После этого примите приглашение Steam. Уже запущенное приложение обработает callback приглашения, подключится к Host и напечатает адрес наподобие `127.0.0.1:25568`. Именно этот адрес нужно добавить в Minecraft как адрес сервера.

Резервный вариант — передать Lobby ID вручную:

```powershell
./steam-tunnel.exe client --lobby 109775241234567890
```

Поддерживается также формат Steam launch parameter:

```powershell
./steam-tunnel.exe +connect_lobby 109775241234567890
```

Остановить приложение можно сочетанием `Ctrl+C`.

## Несколько клиентов

Host обслуживает до восьми клиентов, значение ограничивается параметром `max_clients`. Для пяти друзей создаются пять независимых цепочек:

```text
Minecraft Client -> локальный TCP Client -> отдельное Steam P2P-соединение
                 -> отдельный TunnelSession Host -> отдельный TCP-сокет Minecraft Server
```

Все игроки подключаются к одному Minecraft Server, но трафик, состояние, stream ID, очереди и закрытие соединения изолированы для каждого SteamID. Один Client версии 0.1.0 обслуживает один активный локальный Minecraft TCP-поток; после его закрытия можно подключиться повторно.

## Команды

```text
steam-tunnel.exe host [--minecraft-host HOST] [--minecraft-port PORT] [--config PATH]
steam-tunnel.exe client [--lobby ID] [--local-port PORT] [--config PATH]
steam-tunnel.exe check-steam [--config PATH]
steam-tunnel.exe version
```

`--minecraft-host` и `--minecraft-port` переопределяют конфигурацию Host. `--local-port` — диагностическое переопределение автоматического выбора порта Client. Общий `--config` можно указывать до или после подкоманды.

Если `config.json` отсутствует, применяются безопасные значения по умолчанию. Чтобы изменить параметры, скопируйте `config.example.json` в `config.json` рядом с `.exe`.

| Параметр | По умолчанию | Назначение |
| --- | ---: | --- |
| `steam_app_id` | `480` | AppID прототипа; другое значение запрещено |
| `expected_project_id` | `steam-network-lobby` | Маркер для отклонения чужих Lobby Spacewar |
| `lobby_type` | `friends_only` | Тип Lobby версии 0.1.0 |
| `minecraft_host` | `127.0.0.1` | Адрес Minecraft Server со стороны Host |
| `minecraft_port` | `25565` | Порт Minecraft Server со стороны Host |
| `client_bind_host` | `127.0.0.1` | Локальный адрес слушателя Client |
| `client_port_range_start` | `25566` | Начало диапазона автоматического выбора |
| `client_port_range_end` | `25600` | Конец диапазона автоматического выбора |
| `max_clients` | `8` | Число одновременных клиентов, от 1 до 8 |
| `steam_virtual_port` | `0` | Виртуальный порт SteamNetworkingSockets |
| `pop_fallback_attempts` | `3` | Число лучших доступных SDR POP, проверяемых после трёх обычных переподключений; от 1 до 10 |
| `handshake_timeout_seconds` | `10` | Тайм-аут handshake и подключения к Minecraft |
| `idle_timeout_seconds` | `60` | Тайм-аут неактивного Steam peer |
| `send_queue_limit_bytes` | `4194304` | Лимит очереди одного туннеля |
| `log_level` | `info` | `trace`, `debug`, `info`, `warning`, `error` или `critical` |

Неизвестные ключи и небезопасные значения отклоняются до инициализации сетевого контура. Логи записываются в `logs/steam-tunnel-YYYY-MM-DD.log` относительно рабочей директории.

## Сборка

Требуются:

- Windows 10/11 x64;
- Visual Studio с MSVC и поддержкой C++20;
- CMake 3.25 или новее;
- vcpkg;
- официальный Steamworks SDK.

Steamworks SDK не коммитится в репозиторий. Путь определяется в порядке: CMake-параметр `STEAMWORKS_SDK_PATH`, одноимённая переменная окружения, затем локальная игнорируемая директория `steamworks_sdk/sdk`.

Пример сборки через PowerShell с локальным SDK:

```powershell
cmake -S . -B build -A x64 `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static `
  -DSTEAM_TUNNEL_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix build/dist
```

Если SDK находится в другом месте, добавьте `"-DSTEAMWORKS_SDK_PATH=C:/path/to/steamworks_sdk/sdk"`. Для Debug используется статический `/MTd`, для Release — `/MT`; из сторонних DLL в поставке остаётся только `steam_api64.dll`.

Отдельные группы тестов:

```powershell
ctest --test-dir build -C Debug -L unit --output-on-failure
ctest --test-dir build -C Debug -L integration --output-on-failure
```

Команда установки формирует содержимое `build/dist`:

```text
steam-tunnel.exe
steam_api64.dll
steam_appid.txt
config.example.json
LICENSES.txt
README.md
```

## Архитектура

Главный поток инициализирует Steamworks, обрабатывает Steam callbacks и управляет Lobby/P2P-соединениями. Два потока Asio выполняют TCP I/O, таймеры и операции `TunnelSession`. Длительные TCP-операции не блокируют callback-поток Steam.

Host создаёт Friends Only Lobby и публикует metadata: `project_id`, версию протокола, версию приложения, тип туннеля, SteamID владельца, состояние, криптографический 128-битный `session_nonce` и лимит клиентов. P2P-запрос разрешается только участнику текущего Lobby и только в пределах лимита.

Client проверяет metadata и владельца Lobby до P2P-подключения, затем открывает listener только на `127.0.0.1`. При разрыве P2P выполняются три попытки переподключения с задержками 1, 2 и 4 секунды. Если они неуспешны, Client получает текущий список Steam Datagram Relay POP, сортирует напрямую доступные кластеры по ping и последовательно проверяет до `pop_fallback_attempts` лучших без сохранения результата на диск.

Ошибки P2P записываются вместе с состояниями соединения, числовым `end_reason`, символическим названием причины, диагностикой Steam и известными relay POP. Пользователи в сетевых логах отображаются как `SteamID (nickname)`; недоступный Steam nickname заменяется на `unknown`.

## Протокол туннеля

SteamNetworkingSockets передаёт сообщения надёжно и с сохранением порядка. Каждое сообщение содержит 10-байтовый заголовок в network byte order: версия (1 байт), тип (1 байт), stream ID (4 байта), размер payload (4 байта). Поддерживаются кадры `HandshakeRequest`, `HandshakeResponse`, `Data`, `Close`, `Ping`, `Pong` и `Error`.

Handshake сверяет версию приложения, тип Minecraft Java и случайный nonce текущего Lobby. Размеры входящих payload жёстко проверяются. Один Data payload ограничен 64 КиБ, мелкие TCP-чтения агрегируются до 2 мс. Очереди имеют верхний предел; при переполнении закрывается только соответствующий stream. Heartbeat отправляется через 15 секунд, idle timeout задаётся конфигурацией.

## Ограничения Spacewar/AppID 480

- Steam показывает игру и приглашения как Spacewar, а не Steam P2P Tunnel.
- Оба пользователя должны вручную запустить `steam-tunnel.exe` до отправки или принятия приглашения.
- Принятие приглашения не гарантирует и в этом прототипе не обеспечивает автоматический запуск `steam-tunnel.exe`.
- `steam_appid.txt` с единственной строкой `480` обязателен в рабочей директории рядом с `.exe`.
- Публичный поиск всех Lobby AppID 480 намеренно не используется; доступны приглашение и известный Lobby ID.
- Прототип предназначен только для тестирования и не является самостоятельным Steam-релизом.
- Версия 0.1.0 поддерживает только Windows x64, Minecraft Java Edition, TCP, CLI и один локальный Minecraft Server на Host. Bedrock, UDP, GUI, системная служба и публикация в Steam не входят в объём.

## Ручная проверка

Полная проверка Steam требует двух компьютеров или двух независимых Steam-сессий с разными аккаунтами:

1. На обоих компьютерах выполните `check-steam` и проверьте AppID 480.
2. Запустите Minecraft Server и режим Host; сохраните напечатанный Lobby ID.
3. Заранее запустите Client и проверьте вход сначала через Steam Overlay, затем отдельно через `--lobby`.
4. Подключите Minecraft к напечатанному Client-адресу и проверьте вход в мир и двусторонний трафик не менее 30 минут.
5. Повторите подключение после выхода Minecraft, затем после краткого разрыва P2P.
6. Подключите минимум два Client одновременно; для целевого сценария проверьте пять.
7. Завершите Client, Host и Minecraft Server по очереди и убедитесь, что остальные сессии не зависают.
8. Проверьте занятые порты диапазона и недоступный Minecraft Server.

Автоматические тесты используют loopback TCP и тестовый транспорт; они не заменяют ручную проверку реального Steam Relay, Overlay и Minecraft.

## Диагностика

- `steam_appid.txt is missing` — запускайте `.exe` из директории поставки и проверьте файл `480`.
- Ошибка `SteamAPI_Init` — запустите Steam, войдите в аккаунт и повторите `check-steam`.
- Client не видит приглашение — сначала вручную запустите режим `client`; используйте `--lobby` как резервный путь.
- `Minecraft Server unavailable` — проверьте адрес/порт на Host и что сервер слушает TCP.
- Не найден свободный Client-порт — освободите порт `25566–25600` либо измените диапазон в конфигурации.
- Для подробностей временно задайте `"log_level": "debug"` и изучите файл в `logs/`.

Сторонние компоненты и условия их лицензий перечислены в `LICENSES.txt`.
