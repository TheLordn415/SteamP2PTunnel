# Steam P2P Tunnel — User Guide

[English](#english) · [Русский](#русский) · [README](README.md)

## English

[Get started](#get-started) · [Host or join a lobby](#host-or-join-a-lobby) · [Browser settings](#browser-settings) · [Logs and troubleshooting](#logs-and-troubleshooting)

### Get started

1. On both Windows PCs, use the same version of Steam P2P Tunnel. Run the Windows installer and open **Steam P2P Tunnel** from the Start menu, or extract the entire portable ZIP to a writable folder and run `steam-tunnel.exe`. [Downloads](https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/0.4.2)
2. Open Steam and sign in on both PCs. Steam may show the tunnel as **Spacewar**.
3. The app opens a local browser page with **Host** and **Client**. If the page did not open or you closed it, click the Steam P2P Tunnel icon in the Windows notification area. The tunnel keeps running with the browser closed.

Use the language menu in the top-right corner to switch between English, Russian, and Ukrainian.

### Host or join a lobby

**On the host PC**

1. Start your game server. In the browser, choose **Host** and enter its **Server port**. Pick **TCP**, **UDP**, or **BOTH** according to what your game server uses.
2. Under **Lobby access**, choose **Friends only** or **By invitation**. Click **Create lobby**.
3. Click **Open Steam friends**, find your friend by nickname, and click **Invite**. Steam delivers the invitation. The button shows **Sent** for 60 seconds before you can invite the same friend again. In a friends-only lobby, you can also share the **Lobby ID**.

**On the client PC**

1. Choose **Client**, enter the **Lobby ID** and **Preferred local port**, then click **Join lobby**. You can also accept a Steam invite while the tunnel app is running. In that case the app uses your saved preferred port.
2. Wait for **Connect your game to** to show an address such as `127.0.0.1:25566`. Click **Copy** and paste the address into the game on the client PC. The button briefly shows **Copied**. The app takes the protocol from the host's lobby.

The host's **Server port** and each client's **Preferred local port** belong to different computers. Both can be `25565` if that port is free on the client. If the preferred port is in use, the app tries up to 100 higher ports in order, stopping at `65535`. In **BOTH** mode a candidate must be free for TCP and UDP. Use the address shown in the lobby after connecting.

The lobby shows players, connection state, ping, and traffic. The host can use **Remove** to disconnect a player. **Leave lobby** closes the current tunnel. If the host leaves, all clients disconnect and need a new Lobby ID or invitation. To exit the app, select **Quit application** in the browser or **Quit** in the tray menu.

### Browser settings

Click the gear icon in the top-right corner to open **Settings**. Select a tab, change a value, and click **Apply**. Changes are saved on the current PC. The button is enabled when you have valid changes and the app is ready. If another tab saved changes first, click **Reload settings** and make your edits again. Closing the dialog with unsaved changes asks whether to discard them.

Language and log level changes keep the connection open. When a network change requires a reconnect, the app asks for confirmation. A client reconnects to the current lobby. A host creates a lobby with a new Lobby ID, and all clients need to rejoin. Active game connections close during either operation.

#### Basic

| Setting | What to choose |
| --- | --- |
| **Language** | Pick English, Russian, or Ukrainian, or select **Browser language** to follow your browser's preference. |
| **Lobby access** | **Friends only** allows Steam friends to join by ID. **By invitation** requires a Steam invite. |
| **Server port** | Set the port used by the game server on the host PC. The default is `25565`. |
| **Host protocol** | Choose **TCP**, **UDP**, or **BOTH** to match your server. |
| **Preferred local port** | Set the client's preferred local port. The default is `25566`. |
| **Maximum clients** | Set how many clients can join the host at once, from 1 to 8. The default is 8. |
| **Open browser at startup** | Turn this off if you prefer to open the browser page from the tray. |

#### Network

- **Routing.** Leave **Auto — Steam routing** selected to let Steam choose the route. To choose a relay for this PC, select **Manual**, click **Refresh relay measurements** if needed, then pick a **Local relay POP** and click **Apply**. If Steam cannot reach the selected relay, choose another one or switch back to **Auto**.
- **Reading relay values.** The ping next to a relay in Settings measures the time from this PC to that relay. Lobby **Ping** measures the connection to the other player. The lobby's **Relay** column shows the relay Steam reports for your side of that connection, even in the other player's row. It can stay the same when your friend changes their own relay. Your friend can see the new result on their PC after reconnecting.
- **Queue limit per connection.** Leave **Auto — recommended 4 MiB** for normal play. TCP slows down earlier when Steam estimates that data will wait too long. To change the maximum buffer size, select **Manual** and enter a **Manual limit** between 32 KiB and 64 MiB.

#### Advanced

| Setting | When to change it |
| --- | --- |
| **Target server address** | Keep `127.0.0.1` when the game server runs on the host PC. For a server reachable from the host at a different address, enter its hostname or IP here and set its port under **Basic**. |
| **Host virtual Steam port** | Leave at `0` unless your setup requires a specific Steam virtual port. |
| **Auto relay fallback attempts** | Controls how many alternative Steam relay locations the client can try in **Auto** after ordinary reconnect attempts fail. The default is 3. |
| **Handshake timeout, seconds** / **Idle timeout, seconds** | Set how long the tunnel allows for connection setup and how long a connection can stay idle. Defaults are 10 and 60 seconds. The idle timeout must be at least the handshake timeout. |
| **Browser interface port** | Change the local port used by the browser page. The default is `8080`. The browser moves to the new address after applying the change. |
| **Log level** | Leave **Info** for normal use. Choose **Debug** when investigating a connection problem. |
| **TCP and UDP diagnostics** | Enable on both PCs to record network timings and UDP drops while you play. Click **Apply** to start or stop recording during a session. |
| **Enable browser interface in CLI mode** | Applies when starting from the command line. A normal launch from the Start menu or executable always has a browser interface. |

#### Updates

Open **Settings → Updates** to see your current version or click **Check for updates**. The app also checks in the background at startup, at most once every 24 hours. When a new stable release is available, **Open release on GitHub** takes you to its downloads for the Windows installer and portable ZIP. Choose **Later** to dismiss that version's notification. Update both the host and client before playing together.

### Logs and troubleshooting

Open **Logs** next to **Settings**. Use **Pause** or **Jump to latest** to control the live view. The window shows up to 1 MiB of recent entries. **Copy all** and **Save as…** include the full active log file. Changes to the log level are under **Settings → Advanced**.

To investigate lag, enable **Settings → Advanced → TCP and UDP diagnostics** on the host and client, reproduce the slowdown, and note the time it happened. Use **Logs → Save as…** on both PCs. The log captures Steam ping and route, send and receive delays, the time spent writing to local sockets, and where the tunnel dropped UDP datagrams. Turn off the option and click **Apply** when you finish.

| If you see this | Try this |
| --- | --- |
| The browser page does not open or has lost its connection | Click the tray icon to reopen the correct address. Start the app again if the icon is gone. |
| Steam is unavailable | Open Steam, sign in, and click **Retry Steam** in the browser. |
| The invite did not arrive or the lobby ID fails | Check that both players are on the same version and that the client's tunnel is running. For an invitation-only lobby, ask the host to resend the invite through Steam. |
| The lobby connected, but the game cannot join | On the client, use the exact address under **Connect your game to**. On the host, check that the game server is running and that **Server port** and **Host protocol** match it. |
| The client cannot open a local port | Choose another **Preferred local port**. For **BOTH**, the port must be available for TCP and UDP. |

## Русский

[Первый запуск](#первый-запуск) · [Создание лобби и подключение](#создание-лобби-и-подключение) · [Настройки в браузере](#настройки-в-браузере) · [Журнал и решение проблем](#журнал-и-решение-проблем)

### Первый запуск

1. На обоих компьютерах с Windows используйте одинаковую версию Steam P2P Tunnel. Запустите установщик Windows и откройте **Steam P2P Tunnel** из меню «Пуск» или распакуйте весь portable ZIP в папку с правом записи и запустите `steam-tunnel.exe`. [Скачать приложение](https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/0.4.2)
2. Откройте Steam и войдите в аккаунт на обоих компьютерах. В Steam туннель может отображаться как **Spacewar**.
3. Приложение открывает локальную страницу в браузере с выбором **«Хост»** или **«Клиент»**. Если страница не открылась или вы её закрыли, нажмите значок Steam P2P Tunnel в области уведомлений Windows. Туннель продолжает работать при закрытом браузере.

Язык интерфейса можно переключить в правом верхнем углу страницы. Доступны английский, русский и украинский.

### Создание лобби и подключение

**На компьютере хоста**

1. Запустите игровой сервер. В браузере выберите **«Хост»** и укажите **«Порт сервера»**. В поле **«Протокол хоста»** выберите **TCP**, **UDP** или **BOTH** в зависимости от сервера.
2. В поле **«Доступ к лобби»** выберите **«Только друзья»** или **«По приглашению»**, затем нажмите **«Создать лобби»**.
3. Нажмите **«Открыть друзей Steam»**, найдите друга по нику и нажмите **«Пригласить»**. Друг получит приглашение в Steam. Кнопка показывает **«Отправлено»** в течение 60 секунд, после чего приглашение можно повторить. Для лобби **«Только друзья»** можно также передать другу **Lobby ID**.

**На компьютере клиента**

1. Выберите **«Клиент»**, введите **Lobby ID** и **«Желаемый локальный порт»**, затем нажмите **«Присоединиться»**. Можно также принять приглашение в Steam при запущенном туннеле. В этом случае используется сохранённый желаемый порт.
2. Дождитесь, пока в поле **«Адрес для подключения в игре»** появится адрес, например `127.0.0.1:25566`. Нажмите **«Копировать»** и вставьте адрес в игре на компьютере клиента. На кнопке ненадолго появится **«Скопировано»**. Протокол приложение берёт из лобби хоста.

**«Порт сервера»** хоста и **«Желаемый локальный порт»** клиента относятся к разным компьютерам. Оба могут быть `25565`, если на компьютере клиента этот порт свободен. Если желаемый порт занят, программа по порядку проверяет до 100 следующих портов до `65535` включительно. Для **BOTH** один номер должен быть свободен для TCP и UDP. Используйте адрес, который появился в лобби после подключения.

В лобби видны игроки, состояние соединения, пинг и трафик. Хост может отключить участника кнопкой **«Исключить»**. Кнопка **«Выйти из лобби»** закрывает текущий туннель. Если выходит хост, отключаются все клиенты. Для следующего подключения нужен новый Lobby ID или приглашение. Чтобы закрыть приложение, нажмите **«Завершить программу»** в браузере или выберите выход в меню трея.

### Настройки в браузере

Нажмите значок шестерёнки в правом верхнем углу, чтобы открыть **«Настройки»**. Выберите вкладку, измените значение и нажмите **«Применить»**. Изменения сохраняются на текущем компьютере. Кнопка доступна, когда значения изменены, введены корректно и программа готова их применить. Если другая вкладка раньше сохранила изменения, нажмите **«Загрузить настройки»** и внесите свои правки заново. При закрытии окна с несохранёнными изменениями программа предложит их отбросить.

Язык и уровень логирования можно менять во время игры. Перед сетевым изменением, которое требует переподключения, программа попросит подтверждение. Клиент подключится к текущему лобби заново. У хоста создастся новое лобби с новым ID, и клиентам понадобится снова войти. В обоих случаях текущие игровые соединения закроются.

#### Основные

| Настройка | Что выбрать |
| --- | --- |
| **Язык** | Выберите английский, русский, украинский или **«По языку браузера»**. |
| **Доступ к лобби** | В режиме **«Только друзья»** друзья Steam могут войти по ID. В режиме **«По приглашению»** требуется приглашение Steam. |
| **Порт сервера** | Укажите порт игрового сервера на стороне хоста. По умолчанию `25565`. |
| **Протокол хоста** | Выберите **TCP**, **UDP** или **BOTH** в зависимости от сервера. |
| **Желаемый локальный порт** | Укажите предпочтительный порт на стороне клиента. По умолчанию `25566`. |
| **Максимум клиентов** | Задайте число одновременных клиентов от 1 до 8. По умолчанию 8. |
| **Открывать браузер при запуске** | Снимите флажок, если хотите открывать страницу через значок в трее. |

#### Сеть

- **Маршрутизация.** При выборе **«Авто — маршрутизация Steam»** маршрут выбирает Steam. Чтобы выбрать реле для своего компьютера, переключитесь на **«Вручную»**, при необходимости нажмите **«Обновить измерения реле»**, затем выберите **«Локальный узел реле POP»** и нажмите **«Применить»**. Если Steam не может соединиться с выбранным реле, выберите другой узел или вернитесь в **«Авто»**.
- **Как читать пинг и реле.** Пинг рядом с узлом в настройках измеряется от вашего компьютера до этого узла. **«Пинг»** в лобби показывает задержку соединения с другим игроком. В колонке **«Реле»** указан узел, который Steam сообщает для вашей стороны соединения, даже если это строка друга. Ваш узел может остаться прежним, когда друг меняет свой. Друг увидит результат у себя после переподключения.
- **Лимит очереди на соединение.** Для обычной игры оставьте **«Авто — рекомендуемые 4 МиБ»**. TCP притормаживает раньше, если по оценке Steam данные будут слишком долго ждать отправки. Чтобы изменить максимальный размер буфера, выберите **«Вручную»** и задайте **«Ручной лимит»** от 32 КиБ до 64 МиБ.

#### Дополнительно

| Настройка | Когда менять |
| --- | --- |
| **Адрес целевого сервера** | Оставьте `127.0.0.1`, если сервер работает на компьютере хоста. Если сервер доступен хосту по другому адресу, введите его IP или имя, а порт укажите на вкладке **«Основные»**. |
| **Виртуальный порт Steam хоста** | Оставьте `0`, если вашей настройке Steam не нужен отдельный виртуальный порт. |
| **Попытки резервных реле в «Авто»** | Сколько альтернативных узлов Steam клиент может проверить в режиме **«Авто»** после неудачных обычных переподключений. По умолчанию 3. |
| **Тайм-аут подключения, секунды** / **Тайм-аут простоя, секунды** | Сколько времени даётся на подключение и сколько соединение может простаивать. По умолчанию 10 и 60 секунд соответственно. Тайм-аут простоя должен быть не меньше тайм-аута подключения. |
| **Порт браузерного интерфейса** | Локальный порт страницы управления. По умолчанию `8080`. После применения браузер перейдёт на новый адрес. |
| **Уровень логирования** | Для обычной работы оставьте **«Информация»**. При диагностике соединения выберите **«Отладка»**. |
| **Диагностика TCP и UDP** | Включите на обоих компьютерах, чтобы записывать сетевые задержки и потери UDP во время игры. Кнопка **«Применить»** запускает или останавливает запись прямо во время сессии. |
| **Включать браузерный интерфейс в CLI** | Действует при запуске из командной строки. При обычном запуске из меню «Пуск» или через exe браузерный интерфейс доступен всегда. |

#### Обновления

Откройте **Настройки → Обновления**. Здесь указана текущая версия и доступна кнопка **«Проверить обновления»**. Приложение также проверяет обновления в фоне при запуске, не чаще раза в сутки. Когда выходит стабильная версия, кнопка **«Открыть релиз на GitHub»** ведёт к установщику Windows и portable ZIP. Кнопка **«Позже»** скрывает уведомление об этой версии. Перед совместной игрой обновите и хост, и клиент.

### Журнал и решение проблем

Откройте **«Журнал»** рядом с **«Настройками»**. Кнопки **«Пауза»** и **«К новым записям»** управляют просмотром. В окне видно до 1 МиБ последних записей. Кнопки **«Скопировать всё»** и **«Сохранить как…»** работают со всем активным файлом журнала. Уровень записи можно изменить в **«Настройки → Дополнительно»**.

Чтобы проверить лаги, включите **«Настройки → Дополнительно → Диагностика TCP и UDP»** у хоста и клиента. Воспроизведите лаг и отметьте время, когда он произошёл. На обоих компьютерах используйте **«Журнал → Сохранить как…»**. В журнале будут пинг и маршрут Steam, время приёма и записи в локальные сокеты, а также причины отбрасывания UDP-датаграмм в туннеле. После проверки выключите опцию и нажмите **«Применить»**.

| Что произошло | Что проверить |
| --- | --- |
| Страница не открылась или потеряла соединение | Нажмите значок в трее, чтобы открыть актуальный адрес. Если значка нет, запустите приложение. |
| Steam недоступен | Откройте Steam, войдите в аккаунт и нажмите в браузере **«Повторить подключение к Steam»**. |
| Приглашение не пришло или Lobby ID не работает | Сверьте версии приложения и убедитесь, что у клиента запущен туннель. Для закрытого лобби попросите хоста отправить приглашение через Steam ещё раз. |
| В лобби подключение есть, но игра не входит на сервер | На компьютере клиента используйте точный **«Адрес для подключения в игре»**. На стороне хоста проверьте запуск сервера, **«Порт сервера»** и **«Протокол хоста»**. |
| Не удаётся открыть локальный порт | Выберите другой **«Желаемый локальный порт»**. Для **BOTH** он должен быть свободен для TCP и UDP. |
