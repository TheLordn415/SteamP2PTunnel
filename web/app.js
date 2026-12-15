"use strict";

const texts = {
  logs: ["Logs", "Журнал", "Журнал"],
  logsPause: ["Pause", "Пауза", "Пауза"],
  logsResume: ["Resume", "Продолжить", "Продовжити"],
  logsLatest: ["Jump to latest", "К новым записям", "До нових записів"],
  logsCopy: ["Copy all", "Скопировать всё", "Скопіювати все"],
  logsSave: ["Save as…", "Сохранить как…", "Зберегти як…"],
  logsLive: [
    "Live · updates every 0.5 s",
    "Обновляется · каждые 0,5 с",
    "Наживо · оновлення кожні 0,5 с",
  ],
  logsPaused: [
    "Updates paused",
    "Обновление приостановлено",
    "Оновлення призупинено",
  ],
  logsReading: [
    "Reading older records",
    "Просмотр предыдущих записей",
    "Перегляд попередніх записів",
  ],
  logsLoading: ["Reading logs…", "Чтение журнала…", "Читання журналу…"],
  logsEmpty: [
    "No records yet at the selected log level.",
    "На выбранном уровне логирования записей пока нет.",
    "На вибраному рівні журналювання записів поки немає.",
  ],
  logsScope: [
    "Includes previous runs in the active file. Copy and save use the full file.",
    "Включает предыдущие запуски в активном файле. Копирование и сохранение — весь файл.",
    "Включає попередні запуски в активному файлі. Копіювання та збереження — увесь файл.",
  ],
  logsTruncated: [
    "Only recent records are shown (up to 1 MiB). Copy and save include the whole file.",
    "Показаны последние записи (до 1 МиБ). Копирование и сохранение включают весь файл.",
    "Показано останні записи (до 1 МіБ). Копіювання та збереження включають увесь файл.",
  ],
  logsWorking: [
    "Log operation in progress…",
    "Выполняется операция с журналом…",
    "Виконується операція з журналом…",
  ],
  logsCopied: [
    "Full log copied",
    "Весь журнал скопирован",
    "Увесь журнал скопійовано",
  ],
  logsSaved: [
    "Log file saved",
    "Файл журнала сохранён",
    "Файл журналу збережено",
  ],
  log_unavailable: [
    "The active log file is unavailable. Check the file and its permissions.",
    "Активный файл журнала недоступен. Проверьте файл и права доступа.",
    "Активний файл журналу недоступний. Перевірте файл і права доступу.",
  ],
  log_read_failed: [
    "Cannot read the log. Retry by reopening the journal.",
    "Не удалось прочитать журнал. Закройте и откройте его снова.",
    "Не вдалося прочитати журнал. Закрийте й відкрийте його знову.",
  ],
  log_write_failed: [
    "Cannot save the log. Check available space and folder permissions.",
    "Не удалось сохранить журнал. Проверьте свободное место и доступ к папке.",
    "Не вдалося зберегти журнал. Перевірте вільне місце й доступ до папки.",
  ],
  log_copy_failed: [
    "Cannot copy the full log. Close apps using the clipboard or save it as a file.",
    "Не удалось скопировать весь журнал. Закройте приложения, использующие буфер обмена, или сохраните файл.",
    "Не вдалося скопіювати весь журнал. Закрийте програми, що використовують буфер обміну, або збережіть файл.",
  ],
  log_source_destination: [
    "Choose another file: the active log cannot be replaced.",
    "Выберите другой файл: нельзя заменять активный журнал.",
    "Виберіть інший файл: не можна замінювати активний журнал.",
  ],
  log_dialog_failed: [
    "Cannot open the Windows save dialog. Try again.",
    "Не удалось открыть диалог сохранения Windows. Повторите попытку.",
    "Не вдалося відкрити діалог збереження Windows. Спробуйте знову.",
  ],
  log_operation_busy: [
    "Another log operation is already running. Finish it first.",
    "Другая операция с журналом уже выполняется. Сначала завершите её.",
    "Інша операція з журналом уже виконується. Спочатку завершіть її.",
  ],
  log_operation_failed: [
    "The log operation failed. Please try again.",
    "Не удалось выполнить операцию с журналом. Повторите попытку.",
    "Не вдалося виконати операцію з журналом. Спробуйте знову.",
  ],
  invalid_log_cursor: [
    "The log position changed. Reopen the journal.",
    "Позиция журнала изменилась. Откройте журнал заново.",
    "Позиція журналу змінилася. Відкрийте журнал знову.",
  ],
  settings: ["Settings", "Настройки", "Налаштування"],
  updates: ["Updates", "Обновления", "Оновлення"],
  currentVersion: ["Current version", "Текущая версия", "Поточна версія"],
  checkUpdates: ["Check for updates", "Проверить обновления", "Перевірити оновлення"],
  updateAvailable: ["Update available", "Доступно обновление", "Доступне оновлення"],
  updateVersion: ["Version {version} is available.", "Доступна версия {version}.", "Доступна версія {version}."],
  updateCheckRunning: ["Checking GitHub for updates…", "Проверяем обновления на GitHub…", "Перевіряємо оновлення на GitHub…"],
  updateCurrent: ["No updates available.", "Обновлений нет.", "Оновлень немає."],
  updateCheckFailed: ["Couldn’t check for updates. Try again.", "Не удалось проверить обновления. Попробуйте ещё раз.", "Не вдалося перевірити оновлення. Спробуйте ще раз."],
  openRelease: ["Open release on GitHub", "Открыть релиз на GitHub", "Відкрити реліз на GitHub"],
  updateLater: ["Later", "Позже", "Пізніше"],
  chooseTitle: ["Choose your role", "Выберите режим", "Виберіть режим"],
  chooseHint: [
    "Share your local server or connect to a friend's lobby.",
    "Поделитесь своим сервером или подключитесь к лобби друга.",
    "Поділіться своїм сервером або приєднайтеся до лобі друга.",
  ],
  host: ["Host", "Хост", "Хост"],
  client: ["Client", "Клиент", "Клієнт"],
  hostHint: [
    "Share the server running on your computer.",
    "Откройте друзьям доступ к запущенному у вас серверу.",
    "Надайте друзям доступ до запущеного у вас сервера.",
  ],
  clientHint: [
    "Join using a Lobby ID or Steam invitation.",
    "Подключитесь по Lobby ID или приглашению из Steam.",
    "Приєднайтеся за Lobby ID або запрошенням зі Steam.",
  ],
  hostAction: ["Set up a lobby", "Настроить лобби", "Налаштувати лобі"],
  clientAction: [
    "Connect to a lobby",
    "Подключиться к лобби",
    "Приєднатися до лобі",
  ],
  localHint: [
    "The interface runs locally. Keep the application running while you play.",
    "Интерфейс работает локально. Оставьте программу запущенной во время игры.",
    "Інтерфейс працює локально. Залиште програму запущеною під час гри.",
  ],
  back: ["Back", "Назад", "Назад"],
  hostTitle: ["Create a lobby", "Создать лобби", "Створити лобі"],
  hostSetupHint: [
    "Start your game server first, then enter its port.",
    "Сначала запустите игровой сервер, затем укажите его порт.",
    "Спочатку запустіть ігровий сервер, потім укажіть його порт.",
  ],
  target_port: ["Server port", "Порт сервера", "Порт сервера"],
  connection_type: ["Host protocol", "Протокол хоста", "Протокол хоста"],
  lobby_type: ["Lobby access", "Доступ к лобби", "Доступ до лобі"],
  friendsOnly: ["Friends only", "Только друзья", "Лише друзі"],
  inviteOnly: ["By invitation", "По приглашению", "За запрошенням"],
  targetHint: [
    "Change the target address in Advanced settings.",
    "Адрес целевого сервера можно изменить в дополнительных настройках.",
    "Адресу цільового сервера можна змінити в додаткових налаштуваннях.",
  ],
  createLobby: ["Create lobby", "Создать лобби", "Створити лобі"],
  clientTitle: [
    "Connect to a lobby",
    "Подключиться к лобби",
    "Приєднатися до лобі",
  ],
  clientSetupHint: [
    "Ask the host for the Lobby ID or accept their Steam invitation.",
    "Узнайте Lobby ID у хоста или примите его приглашение в Steam.",
    "Дізнайтеся Lobby ID у хоста або прийміть його запрошення у Steam.",
  ],
  client_port: [
    "Preferred local port",
    "Желаемый локальный порт",
    "Бажаний локальний порт",
  ],
  portHint: [
    "If occupied, we try the next 100 ports. The actual address appears after connecting.",
    "Если порт занят, проверим следующие 100. Фактический адрес появится после подключения.",
    "Якщо порт зайнятий, перевіримо наступні 100. Фактична адреса з’явиться після підключення.",
  ],
  joinLobby: ["Join lobby", "Присоединиться", "Приєднатися"],
  waitingInvite: [
    "Waiting for a Steam invitation",
    "Ожидание приглашения из Steam",
    "Очікування запрошення зі Steam",
  ],
  privateHint: [
    "Private lobbies require a Steam invitation, even with a known ID.",
    "Для закрытого лобби требуется приглашение Steam, даже если вы знаете его ID.",
    "Для закритого лобі потрібне запрошення Steam, навіть якщо ви знаєте його ID.",
  ],
  progressHint: [
    "Steam is establishing the session. You can cancel this operation.",
    "Steam устанавливает соединение. Вы можете отменить операцию.",
    "Steam установлює з’єднання. Ви можете скасувати операцію.",
  ],
  cancel: ["Cancel", "Отмена", "Скасувати"],
  lobbyTitle: ["Your lobby", "Ваше лобби", "Ваше лобі"],
  leaveLobby: ["Leave lobby", "Выйти из лобби", "Вийти з лобі"],
  copy: ["Copy", "Копировать", "Копіювати"],
  copyDone: ["Copied", "Скопировано", "Скопійовано"],
  players: ["Players", "Игроки", "Гравці"],
  openSteam: [
    "Open Steam friends",
    "Открыть друзей Steam",
    "Відкрити друзів Steam",
  ],
  inviteHint: [
    "Friends accept invitations in Steam. Ask them to start the tunnel first.",
    "Друзья принимают приглашения в Steam. Попросите их сначала запустить туннель.",
    "Друзі приймають запрошення у Steam. Попросіть їх спочатку запустити тунель.",
  ],
  friendsTitle: ["Steam friends", "Друзья Steam", "Друзі Steam"],
  friendsSearch: ["Search by nickname", "Поиск по нику", "Пошук за ніком"],
  friendsLoading: ["Loading friends…", "Загружаем друзей…", "Завантажуємо друзів…"],
  friendsEmpty: ["Your Steam friends list is empty.", "Список друзей Steam пуст.", "Список друзів Steam порожній."],
  friendsNoMatches: ["No matching friends.", "Никого не нашли.", "Нікого не знайдено."],
  friendsRetry: ["Try again", "Повторить", "Повторити"],
  friendInvite: ["Invite", "Пригласить", "Запросити"],
  friendInviting: ["Sending…", "Отправляем…", "Надсилаємо…"],
  friendSent: ["Sent", "Отправлено", "Надіслано"],
  friendMember: ["Already in lobby", "Уже в лобби", "Уже в лобі"],
  friendOnline: ["Online", "В сети", "У мережі"],
  friendOffline: ["Offline", "Не в сети", "Поза мережею"],
  friends_unavailable: ["Couldn't load Steam friends.", "Не удалось загрузить друзей Steam.", "Не вдалося завантажити друзів Steam."],
  friends_lobby_changed: ["This lobby is no longer active.", "Это лобби больше не активно.", "Це лобі більше не активне."],
  friend_unavailable: ["This user is no longer available in your friends list.", "Этот пользователь больше недоступен в списке друзей.", "Цей користувач більше недоступний у списку друзів."],
  friend_kicked: ["Removed from this lobby", "Исключён из этого лобби", "Виключено з цього лобі"],
  friend_in_lobby: ["This friend is already in the lobby.", "Этот друг уже в лобби.", "Цей друг уже в лобі."],
  friend_invite_cooldown: ["An invitation was recently sent. Try again in a minute.", "Приглашение уже отправлено. Повторите через минуту.", "Запрошення вже надіслано. Спробуйте за хвилину."],
  friend_invite_failed: ["Steam couldn't send the invitation. Try again.", "Steam не отправил приглашение. Попробуйте ещё раз.", "Steam не надіслав запрошення. Спробуйте ще раз."],
  friendInviteLabel: ["Invite {name}", "Пригласить {name}", "Запросити {name}"],
  player: ["Player", "Игрок", "Гравець"],
  connection: ["Connection", "Соединение", "З’єднання"],
  quality: ["Quality", "Качество", "Якість"],
  traffic: ["Traffic", "Трафик", "Трафік"],
  queue: ["Queue", "Очередь", "Черга"],
  relay: ["Relay", "Реле", "Реле"],
  actions: ["Actions", "Действия", "Дії"],
  emptyPlayers: [
    "No other players have joined yet.",
    "Другие игроки пока не присоединились.",
    "Інші гравці ще не приєдналися.",
  ],
  connectingUI: [
    "Connecting to the application…",
    "Подключение к программе…",
    "Підключення до програми…",
  ],
  quit: ["Quit application", "Завершить программу", "Завершити програму"],
  settingsHint: [
    "Changes are saved on this computer.",
    "Изменения сохраняются на этом компьютере.",
    "Зміни зберігаються на цьому комп’ютері.",
  ],
  close: ["Close", "Закрыть", "Закрити"],
  basic: ["Basic", "Основные", "Основні"],
  network: ["Network", "Сеть", "Мережа"],
  advanced: ["Advanced", "Дополнительно", "Додатково"],
  settingsConflict: [
    "Settings changed in another tab. Reload them before applying changes.",
    "Настройки изменились в другой вкладке. Загрузите их заново перед применением.",
    "Налаштування змінилися в іншій вкладці. Завантажте їх знову перед застосуванням.",
  ],
  reloadSettings: [
    "Reload settings",
    "Загрузить настройки",
    "Завантажити налаштування",
  ],
  language: ["Language", "Язык", "Мова"],
  browserLanguage: [
    "Browser language",
    "По языку браузера",
    "За мовою браузера",
  ],
  max_clients: ["Maximum clients", "Максимум клиентов", "Максимум клієнтів"],
  auto_open_browser: [
    "Open browser at startup",
    "Открывать браузер при запуске",
    "Відкривати браузер під час запуску",
  ],
  hostPreferences: [
    "Host preferences apply when hosting. Clients use the lobby's protocol.",
    "Настройки хоста используются при создании лобби. При подключении протокол определяется лобби.",
    "Налаштування хоста діють під час створення лобі. Під час приєднання протокол визначається лобі.",
  ],
  relay_mode: ["Routing", "Маршрутизация", "Маршрутизація"],
  steamAuto: [
    "Auto — Steam routing",
    "Авто — маршрутизация Steam",
    "Авто — маршрутизація Steam",
  ],
  manual: ["Manual", "Вручную", "Вручну"],
  relay_pop: [
    "Local relay POP",
    "Локальный узел реле POP",
    "Локальний вузол реле POP",
  ],
  refreshRelays: [
    "Refresh relay measurements",
    "Обновить измерения реле",
    "Оновити вимірювання реле",
  ],
  relayHint: [
    "Ping is measured to the relay, not to the host. Manual mode never silently switches to Auto.",
    "Пинг измеряется до реле, а не до хоста. Ручной режим не переключается на «Авто» без вашего выбора.",
    "Пінг вимірюється до реле, а не до хоста. Ручний режим не переходить на «Авто» без вашого вибору.",
  ],
  send_queue_mode: [
    "Queue limit per connection",
    "Лимит очереди на соединение",
    "Ліміт черги на з’єднання",
  ],
  queueAuto: [
    "Auto — recommended 4 MiB",
    "Авто — рекомендуемые 4 МиБ",
    "Авто — рекомендовані 4 МіБ",
  ],
  queueSize: ["Manual limit", "Ручной лимит", "Ручний ліміт"],
  queueHint: [
    "Buffer size, not bandwidth. Range: 32 KiB–64 MiB per connection; Steam reserves an extra 64 KiB for control messages.",
    "Объём буфера, а не скорость. Диапазон: 32 КиБ–64 МиБ на соединение; Steam дополнительно резервирует 64 КиБ для управления.",
    "Обсяг буфера, а не швидкість. Діапазон: 32 КіБ–64 МіБ на з’єднання; Steam додатково резервує 64 КіБ для керування.",
  ],
  target_host: [
    "Target server address",
    "Адрес целевого сервера",
    "Адреса цільового сервера",
  ],
  steam_virtual_port: [
    "Host virtual Steam port",
    "Виртуальный порт Steam хоста",
    "Віртуальний порт Steam хоста",
  ],
  pop_fallback_attempts: [
    "Auto relay fallback attempts",
    "Попытки резервных реле в «Авто»",
    "Спроби резервних реле в «Авто»",
  ],
  handshake_timeout_seconds: [
    "Handshake timeout, seconds",
    "Тайм-аут подключения, секунды",
    "Тайм-аут підключення, секунди",
  ],
  idle_timeout_seconds: [
    "Idle timeout, seconds",
    "Тайм-аут простоя, секунды",
    "Тайм-аут простою, секунди",
  ],
  web_ui_port: [
    "Browser interface port",
    "Порт браузерного интерфейса",
    "Порт браузерного інтерфейсу",
  ],
  log_level: ["Log level", "Уровень логирования", "Рівень журналювання"],
  tcp_latency_diagnostics: [
    "TCP and UDP diagnostics",
    "Диагностика TCP и UDP",
    "Діагностика TCP і UDP",
  ],
  tcpDiagnosticsHint: [
    "Logs network timings and UDP drops during play. Applies without reconnecting.",
    "Записывает сетевые задержки и потери UDP. Применяется без переподключения.",
    "Записує мережеві затримки й втрати UDP. Застосовується без перепідключення.",
  ],
  web_ui_enabled: [
    "Enable browser interface in CLI mode",
    "Включать браузерный интерфейс в CLI",
    "Вмикати браузерний інтерфейс у CLI",
  ],
  advancedHint: [
    "The interface always runs in GUI mode. AppID 480 and the local bind address are fixed.",
    "В режиме GUI интерфейс работает всегда. AppID 480 и локальный адрес привязки фиксированы.",
    "У режимі GUI інтерфейс працює завжди. AppID 480 і локальна адреса прив’язки фіксовані.",
  ],
  apply: ["Apply", "Применить", "Застосувати"],
  confirm: ["Confirm", "Подтвердить", "Підтвердити"],
  technicalDetails: [
    "Technical details",
    "Технические сведения",
    "Технічні відомості",
  ],
  retrySteam: [
    "Retry Steam",
    "Повторить подключение к Steam",
    "Повторити підключення до Steam",
  ],
  offline: [
    "The application is unavailable. Reopen it from the tray.",
    "Программа недоступна. Откройте её заново через значок в трее.",
    "Програма недоступна. Відкрийте її знову через значок у треї.",
  ],
  steam_unavailable: [
    "Steam is unavailable. Start Steam, sign in, and retry.",
    "Steam недоступен. Запустите Steam, войдите в аккаунт и повторите попытку.",
    "Steam недоступний. Запустіть Steam, увійдіть в обліковий запис і повторіть спробу.",
  ],
  session_failed: [
    "The session ended with an error. You can connect again.",
    "Сессия завершилась с ошибкой. Вы можете подключиться снова.",
    "Сесія завершилася з помилкою. Ви можете приєднатися знову.",
  ],
  operation_failed: [
    "The operation failed. Review settings and try again.",
    "Операция не выполнена. Проверьте настройки и повторите попытку.",
    "Операцію не виконано. Перевірте налаштування та повторіть спробу.",
  ],
  invalid_settings: [
    "Check the highlighted fields and allowed ranges.",
    "Проверьте выделенные поля и допустимые значения.",
    "Перевірте виділені поля та допустимі значення.",
  ],
  settings_conflict: [
    "Settings changed in another tab. Reopen settings to load the latest values.",
    "Настройки изменены в другой вкладке. Откройте настройки заново для загрузки актуальных значений.",
    "Налаштування змінено в іншій вкладці. Відкрийте налаштування знову для завантаження актуальних значень.",
  ],
  confirmation_required: [
    "This change requires confirmation.",
    "Изменение требует подтверждения.",
    "Зміна потребує підтвердження.",
  ],
  invalid_control_token: [
    "The application restarted. Please repeat your action.",
    "Программа была перезапущена. Повторите действие.",
    "Програму було перезапущено. Повторіть дію.",
  ],
  queue_full: [
    "The application is busy. Try again shortly.",
    "Программа занята. Повторите попытку чуть позже.",
    "Програма зайнята. Повторіть спробу трохи пізніше.",
  ],
  busy: [
    "An operation is running. Wait or cancel it first.",
    "Операция уже выполняется. Дождитесь завершения или отмените её.",
    "Операція вже виконується. Дочекайтеся завершення або скасуйте її.",
  ],
  cancelled: [
    "Operation cancelled.",
    "Операция отменена.",
    "Операцію скасовано.",
  ],
  host_only: [
    "Only the lobby host can perform this action.",
    "Действие доступно только хосту лобби.",
    "Дія доступна лише хосту лобі.",
  ],
  relay_unavailable: [
    "The selected relay is unavailable. Choose another POP or Auto.",
    "Выбранное реле недоступно. Выберите другой POP или «Авто».",
    "Вибране реле недоступне. Виберіть інший POP або «Авто».",
  ],
  unknown: ["Unknown", "Неизвестно", "Невідомо"],
  creating: ["Creating the lobby…", "Создание лобби…", "Створення лобі…"],
  joining: [
    "Joining the lobby…",
    "Подключение к лобби…",
    "Приєднання до лобі…",
  ],
  stopping: [
    "Stopping the application…",
    "Завершение программы…",
    "Завершення програми…",
  ],
  stoppingHint: [
    "The application is closing the tunnel.",
    "Программа закрывает туннель.",
    "Програма закриває тунель.",
  ],
  connected: ["Connected", "Подключён", "Підключений"],
  active: ["Active", "Активен", "Активний"],
  connecting: ["Connecting", "Подключение", "Підключення"],
  waiting: ["Waiting for players", "Ожидание игроков", "Очікування гравців"],
  waiting_for_lobby: [
    "Waiting for a lobby",
    "Ожидание лобби",
    "Очікування лобі",
  ],
  creating_lobby: ["Creating lobby", "Создание лобби", "Створення лобі"],
  lobby_only: ["In lobby", "В лобби", "У лобі"],
  disconnected: ["Disconnected", "Отключён", "Відключений"],
  kicked: ["Removed", "Исключён", "Виключений"],
  disabled: ["Off", "Выкл.", "Вимк."],
  idle: ["Idle", "Ожидание", "Очікування"],
  opening: ["Opening", "Открытие", "Відкриття"],
  error: ["Error", "Ошибка", "Помилка"],
  localAddress: [
    "Connect your game to",
    "Адрес для подключения в игре",
    "Адреса для підключення у грі",
  ],
  targetAddress: ["Shared server", "Целевой сервер", "Цільовий сервер"],
  waitingPort: [
    "Preparing local port…",
    "Подготовка локального порта…",
    "Підготовка локального порту…",
  ],
  you: ["You", "Вы", "Ви"],
  peer: ["Host", "Хост", "Хост"],
  copied: [
    "Copied to clipboard",
    "Скопировано в буфер обмена",
    "Скопійовано до буфера обміну",
  ],
  copyFailed: [
    "Select the text and copy it manually.",
    "Выделите текст и скопируйте его вручную.",
    "Виділіть текст і скопіюйте його вручну.",
  ],
  kick: ["Remove", "Исключить", "Виключити"],
  kickTitle: ["Remove player?", "Исключить игрока?", "Виключити гравця?"],
  kickMessage: [
    "Their tunnel will close and they will be asked to leave the lobby.",
    "Его туннель будет закрыт, а игрок получит запрос на выход из лобби.",
    "Його тунель буде закрито, а гравець отримає запит на вихід із лобі.",
  ],
  leaveTitle: ["Leave this lobby?", "Выйти из лобби?", "Вийти з лобі?"],
  leaveMessage: [
    "Active game connections will close.",
    "Текущие игровые соединения будут закрыты.",
    "Поточні ігрові з’єднання буде закрито.",
  ],
  hostLeaveMessage: [
    "The lobby and all client tunnels will close. Rejoining requires a new Lobby ID.",
    "Лобби и туннели всех клиентов будут закрыты. Для нового подключения потребуется новый Lobby ID.",
    "Лобі й тунелі всіх клієнтів буде закрито. Для нового підключення знадобиться новий Lobby ID.",
  ],
  quitTitle: [
    "Quit the application?",
    "Завершить программу?",
    "Завершити програму?",
  ],
  quitMessage: [
    "All tunnels will close. Closing only the browser keeps them running.",
    "Все туннели будут закрыты. Закрытие только вкладки браузера сохраняет их работу.",
    "Усі тунелі буде закрито. Закриття лише вкладки браузера зберігає їхню роботу.",
  ],
  discardTitle: [
    "Discard changes?",
    "Отбросить изменения?",
    "Відкинути зміни?",
  ],
  discardMessage: [
    "Your changes have not been applied.",
    "Ваши изменения ещё не применены.",
    "Ваші зміни ще не застосовано.",
  ],
  reconnectTitle: [
    "Apply network changes?",
    "Применить сетевые настройки?",
    "Застосувати мережеві налаштування?",
  ],
  hostReconnect: [
    "The current lobby will close and a NEW Lobby ID will be created. Clients need a new invitation or ID. Active game connections will be interrupted.",
    "Текущее лобби закроется, и будет создан НОВЫЙ Lobby ID. Клиентам потребуются новые приглашения или ID. Игровые соединения прервутся.",
    "Поточне лобі закриється, і буде створено НОВИЙ Lobby ID. Клієнтам знадобляться нові запрошення або ID. Ігрові з’єднання перервуться.",
  ],
  clientReconnect: [
    "Your tunnel will reconnect to the current lobby. Active game connections will be interrupted.",
    "Туннель переподключится к текущему лобби. Игровые соединения прервутся.",
    "Тунель перепідключиться до поточного лобі. Ігрові з’єднання перервуться.",
  ],
  invitationTitle: [
    "Join the invited lobby?",
    "Войти в приглашённое лобби?",
    "Увійти до запрошеного лобі?",
  ],
  invitationMessage: [
    "The current session will close before joining lobby {id}.",
    "Текущая сессия закроется перед входом в лобби {id}.",
    "Поточна сесія закриється перед входом до лобі {id}.",
  ],
  saved: ["Settings saved", "Настройки сохранены", "Налаштування збережено"],
  noChanges: ["No changes", "Нет изменений", "Немає змін"],
  unsaved: ["Unsaved changes", "Есть изменения", "Є зміни"],
  applying: ["Applying…", "Применение…", "Застосування…"],
  measuring: [
    "Measuring relay latency…",
    "Измерение задержки до реле…",
    "Вимірювання затримки до реле…",
  ],
  relayCount: [
    "Available relay POPs: {count}",
    "Доступные узлы реле: {count}",
    "Доступні вузли реле: {count}",
  ],
  noRelays: [
    "No reachable relays yet. Refresh after Steam connects.",
    "Доступных реле пока нет. Обновите измерения после подключения к Steam.",
    "Доступних реле ще немає. Оновіть вимірювання після підключення до Steam.",
  ],
  unavailable: ["Unavailable", "Недоступно", "Недоступно"],
  validationTimeout: [
    "Idle timeout must be at least the handshake timeout.",
    "Тайм-аут простоя должен быть не меньше тайм-аута подключения.",
    "Тайм-аут простою має бути не меншим за тайм-аут підключення.",
  ],
  validationQueue: [
    "Queue limit must be between 32 KiB and 64 MiB.",
    "Лимит очереди должен быть от 32 КиБ до 64 МиБ.",
    "Ліміт черги має бути від 32 КіБ до 64 МіБ.",
  ],
  validationId: [
    "Enter a valid 64-bit Lobby ID containing digits only.",
    "Введите корректный 64-битный Lobby ID, состоящий только из цифр.",
    "Уведіть коректний 64-бітний Lobby ID, що містить лише цифри.",
  ],
  validationPort: [
    "Enter a whole port number from 1 to 65535.",
    "Введите целое число от 1 до 65535.",
    "Уведіть ціле число від 1 до 65535.",
  ],
  requestTimeout: [
    "The operation is still pending. Check its status or cancel it.",
    "Операция ещё не завершена. Проверьте её состояние или отмените её.",
    "Операцію ще не завершено. Перевірте її стан або скасуйте її.",
  ],
  upToDate: [
    "Connected to the local application",
    "Связь с локальной программой установлена",
    "Зв’язок із локальною програмою встановлено",
  ],
  log_trace: ["Trace", "Трассировка", "Трасування"],
  log_debug: ["Debug", "Отладка", "Налагодження"],
  log_info: ["Info", "Информация", "Інформація"],
  log_warning: ["Warning", "Предупреждения", "Попередження"],
  log_error: ["Error", "Ошибки", "Помилки"],
  log_critical: ["Critical", "Критические ошибки", "Критичні помилки"],
  ping: ["Ping", "Пинг", "Пінг"],
  unitMiB: ["MiB", "МиБ", "МіБ"],
  unitKiB: ["KiB", "КиБ", "КіБ"],
  bytes: ["B", "Б", "Б"],
  drops: ["drops", "потери", "втрати"],
};

const $ = (id) => document.getElementById(id);
const names = {
  en: "English",
  ru: "Русский",
  uk: "Українська",
};
const languageIndex = {
  en: 0,
  ru: 1,
  uk: 2,
};
const detectLanguage = () =>
  (navigator.languages || [navigator.language])
    .map((v) => v.split("-")[0])
    .find((v) => names[v]) || "en";
let language = detectLanguage();
const t = (key, values = {}) =>
  Object.entries(values).reduce(
    (s, [k, v]) => s.replaceAll(`{${k}}`, String(v)),
    texts[key]?.[languageIndex[language]] || key,
  );
const clone = (value) => JSON.parse(JSON.stringify(value));
const same = (a, b) =>
  JSON.stringify(
    Object.keys(a)
      .sort()
      .map((k) => [k, a[k]]),
  ) ===
  JSON.stringify(
    Object.keys(b)
      .sort()
      .map((k) => [k, b[k]]),
  );
let data = null,
  token = "",
  lastPhase = "",
  view = "choose",
  refreshing = false,
  connectedUI = false;
let draft = null,
  baseline = null,
  settingsRevision = 0,
  applying = false,
  seenInvite = "0",
  toastTimer;
const dismissedUpdateKey = "steam-tunnel-dismissed-update";
let dismissedUpdate = "",
  updateRequestPending = false,
  updateRequestFailed = false;
try {
  dismissedUpdate = localStorage.getItem(dismissedUpdateKey) || "";
} catch {
  // The popup can still be dismissed for this tab when local storage is unavailable.
}
const pending = new Map(),
  rows = new Map();
let logCursor = "",
  logPaused = false,
  logFollow = true,
  logTruncated = false,
  logFilename = "",
  logReadError = "",
  logActionNotice = "",
  logActionError = "",
  nativeLogBusy = false,
  logTimer,
  logController,
  logSequence = 0,
  logBytes = 0;
const logSegments = [],
  logEncoder = new TextEncoder();

function localize() {
  document.documentElement.lang = language;
  $("open-settings").setAttribute("aria-label", t("settings"));
  $("open-logs").setAttribute("aria-label", t("logs"));
  $("logs-viewport").setAttribute("aria-label", t("logs"));
  document.querySelectorAll("[data-i18n]").forEach((node) => {
    node.textContent = t(node.dataset.i18n);
  });
  $("language-label").textContent = names[language];
  $("language-flag").src = `/flags/${language}.svg`;
  $("language-button").setAttribute(
    "aria-label",
    `${t("language")}: ${names[language]}`,
  );
  document
    .querySelectorAll("[data-language]")
    .forEach((button) =>
      button.setAttribute(
        "aria-current",
        String(button.dataset.language === language),
      ),
    );
  document
    .querySelectorAll('[data-setting="log_level"] option')
    .forEach((option) => {
      option.textContent = t(`log_${option.value}`);
    });
  document
    .querySelector(".settings-tabs")
    .setAttribute("aria-label", t("settings"));
  $("queue-unit").setAttribute("aria-label", t("queueSize"));
  [...$("queue-unit").options].forEach((option) => {
    option.textContent = t(option.value === "1024" ? "unitKiB" : "unitMiB");
  });
  if (data) render(data);
  updateLogState();
}
function setView(next) {
  if (next === view) return;
  const previous = view;
  const section = document.querySelector('[data-view="' + next + '"]');
  const heading = section.querySelector("h1");
  view = next;
  $("setup-announcement").textContent = "";
  document.querySelectorAll("[data-view]").forEach((panel) => {
    panel.hidden = panel !== section;
    panel.classList.toggle("view-enter", panel === section);
  });
  window.scrollTo({ top: 0, behavior: "instant" });
  if (document.querySelector("dialog[open]")) return;
  const returningToRole =
    next === "choose" && ["host", "client"].includes(previous);
  const focus = returningToRole ? $("choose-" + previous) : heading;
  focus.focus({ preventScroll: true });
}
document.querySelectorAll("[data-view]").forEach((panel) => {
  panel.addEventListener("animationend", (event) => {
    if (event.target === panel) panel.classList.remove("view-enter");
  });
});
function notify(message) {
  $("toast").textContent = message;
  $("toast").hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    $("toast").hidden = true;
  }, 4500);
}
function showError(error) {
  if (error.code === "cancelled") return;
  notify(t(error.code || "operation_failed"));
  if (error.detail) {
    $("runtime-error").hidden = false;
    $("runtime-error-text").textContent = t(error.code || "operation_failed");
    $("runtime-error-detail").textContent = error.detail;
  }
}
function confirmAction(title, message) {
  if ($("confirm-dialog").open) return Promise.resolve(false);
  $("confirm-title").textContent = title;
  $("confirm-message").textContent = message;
  return new Promise((resolve) => {
    const finish = (value) => {
      $("confirm-dialog").close();
      $("confirm-no").onclick = null;
      $("confirm-yes").onclick = null;
      resolve(value);
    };
    $("confirm-no").onclick = () => finish(false);
    $("confirm-yes").onclick = () => finish(true);
    $("confirm-dialog").oncancel = (event) => {
      event.preventDefault();
      finish(false);
    };
    $("confirm-dialog").showModal();
    $("confirm-no").focus();
  });
}
async function fetchJSON(path, options = {}) {
  const response = await fetch(path, {
    ...options,
    cache: "no-store",
    signal: options.signal || AbortSignal.timeout(6000),
  });
  const result = await response.json();
  if (!response.ok)
    throw { code: result.error || "operation_failed", detail: result.detail };
  return result;
}
function acceptBootstrap(boot) {
  if (token && token !== boot.control_token) {
    for (const waiter of pending.values()) {
      clearTimeout(waiter.timer);
      waiter.reject({ code: "invalid_control_token" });
    }
    pending.clear();
  }
  token = boot.control_token;
  render(boot);
}
async function command(action, extra = {}, timeoutMs = 120000) {
  const id = crypto.randomUUID();
  let timer;
  const completion = new Promise((resolve, reject) => {
    if (timeoutMs)
      timer = setTimeout(() => {
        pending.delete(id);
        reject({ code: "requestTimeout" });
      }, timeoutMs);
    pending.set(id, { resolve, reject, timer });
  });
  // The result can arrive before the POST completes.
  completion.catch(() => {});
  try {
    await fetchJSON("/api/commands", {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "X-Steam-Tunnel-Token": token,
      },
      body: JSON.stringify({ action, id, ...extra }),
    });
    await refresh();
    return await completion;
  } catch (error) {
    clearTimeout(timer);
    pending.delete(id);
    if (error.code === "invalid_control_token") {
      const boot = await fetchJSON("/api/bootstrap");
      acceptBootstrap(boot);
    }
    throw error;
  }
}
function settleOperations(snapshot) {
  for (const operation of snapshot.operations || []) {
    const waiter = pending.get(operation.id);
    if (!waiter || operation.state === "running") continue;
    clearTimeout(waiter.timer);
    pending.delete(operation.id);
    if (["succeeded", "cancelled"].includes(operation.state))
      waiter.resolve(operation);
    else
      waiter.reject({ code: operation.error_code, detail: operation.detail });
  }
}
async function refresh() {
  if (refreshing) return;
  refreshing = true;
  try {
    const snapshot = await fetchJSON("/api/status");
    connectedUI = true;
    render(snapshot);
    settleOperations(snapshot);
    $("connection-lost").hidden = true;
    $("health-text").textContent = t("upToDate");
    $("health-dot").classList.remove("unavailable");
  } catch {
    connectedUI = false;
    $("connection-lost").hidden = false;
    $("health-text").textContent = t("offline");
    $("health-dot").classList.add("unavailable");
  } finally {
    refreshing = false;
    updateLogState();
    renderUpdate();
  }
}
async function poll() {
  await refresh();
  setTimeout(poll, 1000);
}
function bytes(value) {
  if (value == null) return "—";
  const unit = value >= 1048576 ? 1048576 : value >= 1024 ? 1024 : 1;
  return `${new Intl.NumberFormat(language, {
    maximumFractionDigits: unit === 1 ? 0 : 1,
  }).format(value / unit)} ${t(
    unit === 1048576 ? "unitMiB" : unit === 1024 ? "unitKiB" : "bytes",
  )}`;
}
function renderPlayers(snapshot) {
  const host = snapshot.application.mode === "host",
    visible = new Set();
  $("actions-header").hidden = !host;
  for (const player of snapshot.players) {
    visible.add(player.steam_id);
    let entry = rows.get(player.steam_id);
    if (!entry) {
      const row = document.createElement("tr"),
        cells = [];
      for (let i = 0; i < 8; i++) {
        const cell = document.createElement("td");
        row.append(cell);
        cells.push(cell);
      }
      const name = document.createElement("div"),
        meta = document.createElement("div");
      name.className = "player-name";
      meta.className = "player-meta";
      cells[0].append(name, meta);
      const state = document.createElement("span"),
        channels = document.createElement("span");
      channels.className = "channel-meta";
      cells[1].append(state, channels);
      const traffic = document.createElement("span"),
        udp = document.createElement("span");
      udp.className = "channel-meta";
      cells[4].append(traffic, udp);
      entry = { row, cells, name, meta, state, channels, traffic, udp };
      rows.set(player.steam_id, entry);
      $("players").append(row);
    }
    entry.name.textContent = player.nickname || t("unknown");
    entry.meta.textContent = `${t(player.host ? "host" : "client")} · ${player.steam_id}`;
    entry.state.className = `badge ${player.connection_state}`;
    entry.state.textContent = t(player.connection_state);
    entry.channels.textContent = `TCP: ${t(player.tcp_state)} · UDP: ${t(player.udp_state)}`;
    entry.cells[2].textContent =
      player.ping_ms == null ? "—" : `${player.ping_ms} ms`;
    entry.cells[3].textContent =
      player.local_connection_quality == null
        ? "—"
        : `${Math.round(player.local_connection_quality * 100)}%`;
    entry.traffic.textContent = `↑ ${bytes(player.bytes_sent)} / ↓ ${bytes(player.bytes_received)}`;
    entry.udp.textContent = `TCP ${bytes(player.tcp_bytes_sent)} / ${bytes(
      player.tcp_bytes_received,
    )} · UDP ${bytes(player.udp_bytes_sent)} / ${bytes(
      player.udp_bytes_received,
    )} (${player.udp_datagrams_sent}/${
      player.udp_datagrams_received
    }; ${t("drops")}: ${player.udp_dropped_datagrams})`;
    entry.cells[5].textContent =
      player.pending_reliable_bytes == null
        ? "—"
        : `${bytes(
            (player.pending_reliable_bytes || 0) +
              (player.pending_unreliable_bytes || 0),
          )} / ${bytes(player.send_queue_limit_bytes ?? snapshot.effective_queue_limit_bytes)}`;
    entry.cells[6].textContent = player.relay_pop || "—";
    entry.cells[7].hidden = !host;
    let button = entry.cells[7].querySelector("button");
    if (host && !player.host && player.connection_state !== "kicked") {
      if (!button) {
        button = document.createElement("button");
        button.className = "quiet kick-button";
        button.dataset.kick = player.steam_id;
        entry.cells[7].append(button);
      }
      button.textContent = t("kick");
      button.setAttribute(
        "aria-label",
        `${t("kick")} ${player.nickname || player.steam_id}`,
      );
      button.disabled = snapshot.application.busy;
    } else if (button) button.remove();
  }
  for (const [id, entry] of rows)
    if (!visible.has(id)) {
      entry.row.remove();
      rows.delete(id);
    }
  $("empty-players").hidden = snapshot.players.length > 1;
  $("player-count").textContent = String(snapshot.players.length);
}
function render(snapshot) {
  data = snapshot;
  if (snapshot.ui_url && new URL(snapshot.ui_url).origin !== location.origin) {
    location.assign(snapshot.ui_url);
    return;
  }
  const selected = names[snapshot.config.language]
    ? snapshot.config.language
    : detectLanguage();
  if (selected !== language) {
    language = selected;
    localize();
    return;
  }
  renderUpdate();
  const phase = snapshot.application.phase;
  $("progress-title").textContent = t(phase);
  $("progress-hint").textContent = t(
    phase === "stopping" ? "stoppingHint" : "progressHint",
  );
  $("cancel-operation").hidden = phase === "stopping";
  if (phase !== lastPhase) {
    if (phase === "lobby") setView("lobby");
    else if (["creating", "joining", "stopping"].includes(phase))
      setView("progress");
    else if (["host", "client"].includes(phase)) setView(phase);
    else if (
      lastPhase &&
      ["lobby", "creating", "joining", "stopping"].includes(lastPhase)
    )
      setView("choose");
    lastPhase = phase;
  }
  $("identity").textContent = snapshot.local_user.nickname || "";
  $("runtime-error").hidden = !snapshot.application.error_code;
  $("runtime-error-text").textContent = t(
    snapshot.application.error_code || "operation_failed",
  );
  $("runtime-error-detail").textContent =
    snapshot.application.error_detail || "";
  $("retry-steam").hidden =
    snapshot.application.error_code !== "steam_unavailable";
  const host = snapshot.application.mode === "host";
  $("lobby-id").textContent = snapshot.lobby.id;
  $("endpoint-label").textContent = t(host ? "targetAddress" : "localAddress");
  $("endpoint").textContent = host
    ? snapshot.application.target_address ||
      `${snapshot.config.target_host}:${snapshot.config.target_port}`
    : snapshot.application.local_port
      ? `127.0.0.1:${snapshot.application.local_port}`
      : t("waitingPort");
  $("lobby-summary").textContent =
    `${t(host ? "host" : "client")} · ${snapshot.application.tunnel_type.toUpperCase()} · ${t(snapshot.lobby.session_status)}`;
  $("path-local").textContent = snapshot.local_user.nickname || t("you");
  $("path-peer").textContent = host
    ? t("players")
    : snapshot.players.find((p) => p.host)?.nickname || t("peer");
  $("connection-path").classList.toggle(
    "connected",
    snapshot.players.some(
      (p) => !p.host && ["connected", "active"].includes(p.connection_state),
    ),
  );
  const friendsAvailable = host && phase === "lobby" && snapshot.lobby.id !== "0";
  $("invite-hint").hidden = !friendsAvailable;
  $("open-steam-friends").hidden = !friendsAvailable;
  if ($("friends-dialog").open) {
    if (!friendsAvailable || friendPanel?.lobbyId !== snapshot.lobby.id)
      $("friends-dialog").close();
    else renderFriends(friendPanel);
  }
  document.querySelector('[data-copy="endpoint"]').disabled =
    !host && !snapshot.application.local_port;
  renderPlayers(snapshot);
  updateLogState();
  if ($("settings-dialog").open) {
    updateRelays();
    updateSettingsState();
  }
  const invite = snapshot.application.pending_lobby_id;
  if (
    invite &&
    invite !== "0" &&
    invite !== seenInvite &&
    !snapshot.application.busy &&
    !$("settings-dialog").open &&
    !$("friends-dialog").open &&
    !$("logs-dialog").open &&
    !$("confirm-dialog").open
  ) {
    seenInvite = invite;
    confirmAction(t("invitationTitle"), t("invitationMessage", { id: invite }))
      .then((accepted) =>
        command(
          accepted ? "join" : "decline_invite",
          accepted ? { lobby_id: invite, confirmed: true } : {},
        ),
      )
      .catch(showError);
  }
}

let friendPanel;
const friendHeaders = () => ({ "X-Steam-Tunnel-Token": token });

function renderFriends(panel) {
  const query = $("friends-search").value.trim().normalize("NFC").toLocaleLowerCase(language);
  const collator = new Intl.Collator(language, { sensitivity: "base" });
  const friends = [...panel.friends].sort((a, b) =>
    Number(b.online) - Number(a.online) ||
    collator.compare(a.nickname, b.nickname) ||
    a.steam_id.localeCompare(b.steam_id),
  );
  const members = new Map(data.players.map((player) => [player.steam_id, player]));
  let visible = 0;
  let position = $("friends-list").firstElementChild;
  for (const friend of friends) {
    const id = friend.steam_id;
    let row = panel.rows.get(id);
    if (!row) {
      row = makeFriendRow(panel, id);
      panel.rows.set(id, row);
    }
    if (row.item !== position) $("friends-list").insertBefore(row.item, position);
    position = row.item.nextElementSibling;
    row.item.hidden = !friend.nickname.normalize("NFC").toLocaleLowerCase(language).includes(query);
    if (!row.item.hidden) visible++;
    row.name.textContent = row.name.title = friend.nickname;
    row.presence.textContent = t(friend.online ? "friendOnline" : "friendOffline");
    row.presence.classList.toggle("online", friend.online);
    row.initial.textContent = [...friend.nickname][0]?.toLocaleUpperCase(language) || "?";
    const player = members.get(id);
    const state = player?.connection_state === "kicked" ? "friend_kicked"
      : player?.lobby_member ? "friendMember"
      : panel.pending.has(id) ? "friendInviting"
      : Math.max(panel.cooldowns.get(id) || 0, panel.sent.get(id) || 0) > performance.now()
        ? "friendSent" : "friendInvite";
    row.button.disabled = state !== "friendInvite" || panel.loading || !connectedUI;
    row.button.dataset.inviteState = state;
    row.button.textContent = t(state);
    row.button.setAttribute("aria-label", state === "friendInvite"
      ? t("friendInviteLabel", { name: friend.nickname }) : t(state));
    const error = panel.errors.get(id);
    row.error.hidden = !error;
    row.error.textContent = error ? t(error) : "";
    if (friend.avatar && !row.item.hidden && !row.avatarSrc && !row.fetching &&
        panel.avatarRequests < 6 && (!row.retryAvatarAt || performance.now() >= row.retryAvatarAt)) {
      void loadFriendAvatar(panel, id, row);
    }
  }
  const ids = new Set(friends.map((friend) => friend.steam_id));
  for (const [id, row] of panel.rows) {
    if (ids.has(id)) continue;
    if (row.avatarSrc) URL.revokeObjectURL(row.avatarSrc);
    row.item.remove();
    panel.rows.delete(id);
  }
  const message = panel.error || (panel.loading ? "friendsLoading"
    : friends.length === 0 ? "friendsEmpty" : visible === 0 ? "friendsNoMatches" : "");
  const status = $("friends-status");
  status.hidden = !message;
  const text = message ? t(message) : "";
  if (status.textContent !== text) status.textContent = text;
  $("retry-friends").hidden = !panel.error;
}

function makeFriendRow(panel, id) {
  const item = document.createElement("li");
  item.className = "friend-row";
  const avatar = document.createElement("span");
  avatar.className = "friend-avatar";
  avatar.setAttribute("aria-hidden", "true");
  const initial = document.createElement("span");
  const image = document.createElement("img");
  image.alt = "";
  image.width = image.height = 32;
  image.hidden = true;
  avatar.append(initial, image);
  const identity = document.createElement("span");
  identity.className = "friend-identity";
  const name = document.createElement("span");
  name.className = "friend-name";
  const presence = document.createElement("span");
  presence.className = "friend-presence";
  identity.append(name, presence);
  const button = document.createElement("button");
  button.type = "button";
  button.className = "invite-primary";
  button.onclick = () => inviteFriend(panel, id);
  const error = document.createElement("p");
  error.className = "friend-error";
  error.setAttribute("role", "status");
  item.append(avatar, identity, button, error);
  return { item, initial, image, name, presence, button, error };
}

async function loadFriendAvatar(panel, id, row) {
  row.fetching = true;
  panel.avatarRequests++;
  row.retryAvatarAt = performance.now() + 5000;
  try {
    const response = await fetch(`/api/friends/avatar/${encodeURIComponent(id)}`, {
      headers: friendHeaders(), cache: "no-store", signal: panel.controller.signal,
    });
    if (!response.ok) return;
    const avatar = await response.blob();
    if (panel !== friendPanel || panel.rows.get(id) !== row) return;
    row.avatarSrc = URL.createObjectURL(avatar);
    row.image.src = row.avatarSrc;
    row.image.hidden = false;
  } catch {
    // The initial remains visible when an image is unavailable.
  } finally {
    row.fetching = false;
    panel.avatarRequests--;
    if (panel === friendPanel && row.avatarSrc) renderFriends(panel);
  }
}

async function refreshFriends(panel) {
  if (panel !== friendPanel || panel.loading || panel.refreshing || document.hidden) return;
  panel.refreshing = true;
  try {
    const roster = await fetchJSON("/api/friends", {
      headers: friendHeaders(), signal: AbortSignal.any([panel.controller.signal, AbortSignal.timeout(6000)]),
    });
    if (panel !== friendPanel || roster.lobby_id !== panel.lobbyId) return;
    const now = performance.now();
    panel.friends = roster.friends;
    for (const friend of roster.friends) {
      panel.cooldowns.set(friend.steam_id, now + friend.cooldown_ms);
      if (friend.cooldown_ms > 0) panel.sent.delete(friend.steam_id);
    }
    panel.error = "";
  } catch (error) {
    if (panel === friendPanel) panel.error = error.code || "friends_unavailable";
  } finally {
    panel.refreshing = false;
    if (panel === friendPanel) renderFriends(panel);
  }
}

async function loadFriends(panel) {
  panel.loading = true;
  panel.error = "";
  renderFriends(panel);
  try {
    await command("load_friends", { lobby_id: panel.lobbyId }, 12000);
  } catch (error) {
    if (panel === friendPanel) panel.error = error.code || "friends_unavailable";
  } finally {
    panel.loading = false;
  }
  if (panel !== friendPanel) return;
  if (panel.error) renderFriends(panel);
  else await refreshFriends(panel);
}

async function inviteFriend(panel, id) {
  if (panel !== friendPanel || panel.pending.has(id)) return;
  panel.pending.add(id);
  panel.errors.delete(id);
  renderFriends(panel);
  try {
    await command("invite_friend", { lobby_id: panel.lobbyId, friend_id: id }, 12000);
    panel.sent.set(id, performance.now() + 60000);
  } catch (error) {
    if (error.code !== "friend_invite_cooldown")
      panel.errors.set(id, error.code || "friend_invite_failed");
  } finally {
    panel.pending.delete(id);
    if (panel === friendPanel) {
      renderFriends(panel);
      await refreshFriends(panel);
    }
  }
}

$("open-steam-friends").onclick = () => {
  const panel = {
    lobbyId: data.lobby.id, friends: [], rows: new Map(), pending: new Set(),
    cooldowns: new Map(), sent: new Map(), errors: new Map(),
    controller: new AbortController(), avatarRequests: 0,
  };
  friendPanel = panel;
  $("friends-search").value = "";
  $("friends-dialog").showModal();
  $("friends-search").focus();
  void loadFriends(panel);
  panel.timer = setInterval(() => {
    if (!panel.error) void refreshFriends(panel);
  }, 1000);
};
$("close-friends").onclick = () => $("friends-dialog").close();
$("retry-friends").onclick = () => {
  if (friendPanel) void loadFriends(friendPanel);
};
$("friends-search").oninput = () => {
  if (friendPanel) renderFriends(friendPanel);
};
$("friends-dialog").addEventListener("close", () => {
  if (!friendPanel || $("friends-dialog").open) return;
  clearInterval(friendPanel.timer);
  friendPanel.controller.abort();
  for (const row of friendPanel.rows.values())
    if (row.avatarSrc) URL.revokeObjectURL(row.avatarSrc);
  friendPanel = undefined;
  $("friends-list").replaceChildren();
  if (!$("open-steam-friends").hidden) $("open-steam-friends").focus();
  else document.querySelector("[data-view]:not([hidden]) h1")?.focus();
});

function populateSetup() {
  if (!data) return;
  $("host-port").value = data.config.target_port;
  $("host-protocol").value = data.config.connection_type;
  $("host-access").value = data.config.lobby_type;
  $("client-port").value = data.config.client_port;
  document.querySelectorAll(".setup-field input").forEach((input) => {
    showSetupFieldError(input, "");
  });
}
function validateSetupField(input) {
  let key = "";
  if (input.id === "lobby-input") {
    const id = input.value.trim();
    if (!/^[1-9][0-9]{0,19}$/.test(id) || BigInt(id) > 18446744073709551615n)
      key = "validationId";
  } else if (!input.validity.valid) key = "validationPort";
  showSetupFieldError(input, key);
  return !key;
}
function showSetupFieldError(input, key) {
  const error = $(input.id + "-error");
  if (key) {
    error.dataset.i18n = key;
    error.textContent = t(key);
    input.setAttribute("aria-invalid", "true");
  } else {
    delete error.dataset.i18n;
    error.textContent = "";
    input.removeAttribute("aria-invalid");
  }
  error.hidden = !key;
}
function validSetup(form) {
  const invalid = [...form.querySelectorAll(".setup-field input")].filter(
    (input) => !validateSetupField(input),
  )[0];
  const message =
    invalid && document.activeElement === invalid
      ? $(invalid.id + "-error").textContent
      : "";
  $("setup-announcement").textContent = message;
  invalid?.focus();
  return !invalid;
}
async function submitSetup(form, action, payload) {
  const button = form.querySelector('button[type="submit"]');
  button.setAttribute("aria-disabled", "true");
  form.setAttribute("aria-busy", "true");
  try {
    await command(action, payload);
  } catch (error) {
    showError(error);
  } finally {
    form.removeAttribute("aria-busy");
    button.removeAttribute("aria-disabled");
  }
}
async function goHome() {
  if (!data) {
    setView("choose");
    return;
  }
  if (
    data.lobby.id !== "0" &&
    !(await confirmAction(
      t("leaveTitle"),
      t(data.application.mode === "host" ? "hostLeaveMessage" : "leaveMessage"),
    ))
  )
    return;
  if (
    data.lobby.id !== "0" ||
    data.application.busy ||
    data.application.mode === "client"
  )
    await command("leave");
  setView("choose");
}
function updateRelays() {
  if (!draft || !data) return;
  const signature = JSON.stringify(data.relays) + draft.relay_pop + language;
  if ($("relay-pop").dataset.signature !== signature) {
    const options = data.relays.map(
      (pop) => new Option(`${pop.code} · ${pop.ping_ms} ms`, pop.code),
    );
    if (!data.relays.some((pop) => pop.code === draft.relay_pop))
      options.unshift(
        new Option(
          draft.relay_pop ? `${draft.relay_pop} · ${t("unavailable")}` : "—",
          draft.relay_pop,
        ),
      );
    $("relay-pop").replaceChildren(...options);
    $("relay-pop").value = draft.relay_pop;
    $("relay-pop").dataset.signature = signature;
  }
  $("relay-measurement").textContent = data.relay_measuring
    ? t("measuring")
    : data.relays.length
      ? t("relayCount", { count: data.relays.length })
      : t("noRelays");
}
function openSettings() {
  if (!data) return;
  baseline = clone(data.config);
  draft = clone(baseline);
  settingsRevision = data.config_revision;
  document.querySelectorAll("[data-setting]").forEach((input) => {
    if (input.type === "checkbox") input.checked = draft[input.dataset.setting];
    else input.value = draft[input.dataset.setting];
    input.removeAttribute("aria-invalid");
  });
  $("queue-unit").value = "1048576";
  $("queue-limit").value = draft.send_queue_limit_bytes / 1048576;
  $("settings-conflict").hidden = true;
  $("settings-error").hidden = true;
  updateRelays();
  updateSettingsState();
  renderUpdate();
  if (!$("settings-dialog").open) {
    $("tab-basic").click();
    $("settings-dialog").showModal();
    $("tab-basic").focus();
  }
}
function updateSettingsState() {
  if (!draft || !data) return;
  let valid = true,
    error = "";
  document.querySelectorAll("[data-setting]").forEach((input) => {
    input.disabled = applying;
    if (input.dataset.setting === "relay_pop")
      input.disabled = applying || draft.relay_mode !== "manual";
    if (!input.disabled && !input.checkValidity()) {
      valid = false;
      input.setAttribute("aria-invalid", "true");
    } else input.removeAttribute("aria-invalid");
  });
  $("queue-limit").disabled = applying || draft.send_queue_mode !== "manual";
  $("queue-unit").disabled = $("queue-limit").disabled;
  if (draft.idle_timeout_seconds < draft.handshake_timeout_seconds) {
    valid = false;
    error = t("validationTimeout");
  }
  if (
    !Number.isInteger(draft.send_queue_limit_bytes) ||
    draft.send_queue_limit_bytes < 32768 ||
    draft.send_queue_limit_bytes > 67108864
  ) {
    valid = false;
    error = t("validationQueue");
  }
  if (draft.relay_mode === "manual" && !draft.relay_pop) {
    valid = false;
    error = t("relay_unavailable");
  }
  const host = draft.target_host.trim();
  if (
    !host ||
    /[\s\u0000-\u001f\u007f]/.test(draft.target_host) ||
    ["0.0.0.0", "255.255.255.255", "::"].includes(host)
  ) {
    valid = false;
  }
  const conflict = data.config_revision !== settingsRevision && !applying;
  $("settings-conflict").hidden = !conflict;
  const dirty = !same(draft, baseline);
  $("apply-settings").disabled =
    !dirty ||
    !valid ||
    applying ||
    conflict ||
    data.application.busy ||
    !connectedUI;
  $("settings-status").textContent = t(
    applying ? "applying" : dirty ? "unsaved" : "noChanges",
  );
  $("settings-error").hidden = valid;
  $("settings-error").textContent = error || t("invalid_settings");
}
async function closeSettings() {
  if (
    !applying &&
    draft &&
    !same(draft, baseline) &&
    !(await confirmAction(t("discardTitle"), t("discardMessage")))
  )
    return;
  $("settings-dialog").close();
}
function interrupts(next) {
  if (!data || data.lobby.id === "0") return false;
  const before = data.config,
    host = data.application.mode === "host";
  const common = [
    "relay_mode",
    "relay_pop",
    "handshake_timeout_seconds",
    "idle_timeout_seconds",
  ];
  const role = host
    ? [
        "target_host",
        "target_port",
        "connection_type",
        "lobby_type",
        "max_clients",
        "steam_virtual_port",
      ]
    : ["client_port", "pop_fallback_attempts"];
  const limit = (c) =>
    c.send_queue_mode === "auto" ? 4194304 : c.send_queue_limit_bytes;
  return (
    [...common, ...role].some((key) => before[key] !== next[key]) ||
    limit(before) !== limit(next)
  );
}

$("choose-host").onclick = () => {
  populateSetup();
  setView("host");
};
$("choose-client").onclick = async () => {
  populateSetup();
  setView("client");
  try {
    await command("client");
  } catch (error) {
    showError(error);
  }
};
$("home-link").onclick = (event) => {
  event.preventDefault();
  goHome().catch(showError);
};
document.querySelectorAll("[data-back]").forEach((button) => {
  button.onclick = () => goHome().catch(showError);
});
document.querySelectorAll(".setup-field input").forEach((input) => {
  input.addEventListener("input", () => {
    $("setup-announcement").textContent = "";
    if (input.hasAttribute("aria-invalid")) validateSetupField(input);
  });
});
$("host-form").onsubmit = (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  if (!data || form.hasAttribute("aria-busy") || !validSetup(form)) return;
  const config = {
    ...data.config,
    target_port: Number($("host-port").value),
    connection_type: $("host-protocol").value,
    lobby_type: $("host-access").value,
  };
  submitSetup(form, "host", { config, revision: data.config_revision });
};
$("client-form").onsubmit = (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  if (!data || form.hasAttribute("aria-busy") || !validSetup(form)) return;
  submitSetup(form, "join", {
    lobby_id: $("lobby-input").value.trim(),
    config: { ...data.config, client_port: Number($("client-port").value) },
    revision: data.config_revision,
  });
};
$("cancel-operation").onclick = () => command("cancel").catch(showError);
$("leave-lobby").onclick = () => goHome().catch(showError);
$("quit").onclick = async () => {
  if (await confirmAction(t("quitTitle"), t("quitMessage"))) {
    try {
      await command("shutdown");
    } catch (error) {
      if (connectedUI) showError(error);
    }
  }
};
$("retry-steam").onclick = () => command("retry_steam").catch(showError);
$("refresh-relays").onclick = () => command("relays").catch(showError);
$("open-settings").onclick = openSettings;

function renderUpdate() {
  const update = data?.update;
  if (update?.state === "checking") updateRequestFailed = false;
  const checking = updateRequestPending || update?.state === "checking";
  const failed = updateRequestFailed || update?.state === "failed";
  const available = !!(update?.version && update.url);
  const detail = available ? t("updateVersion", { version: update.version }) : "";
  const status = checking ? t("updateCheckRunning")
    : failed ? t("updateCheckFailed")
    : available ? detail
    : update?.state === "checked" ? t("updateCurrent") : "";
  $("current-version").textContent = data?.application.version || "—";
  const statusLabel = $("update-status");
  if (statusLabel.textContent !== status) statusLabel.textContent = status;
  $("check-updates").setAttribute("aria-disabled", String(checking || !connectedUI));
  const releaseLink = $("settings-release-link");
  releaseLink.hidden = !available || checking || failed;
  if (available) {
    releaseLink.href = update.url;
    $("update-popup-link").href = update.url;
  }

  const popup = $("update-popup");
  popup.hidden = !available || update.version === dismissedUpdate;
  const popupDetail = $("update-popup-detail");
  if (popupDetail.textContent !== detail) popupDetail.textContent = detail;
}

function dismissUpdate() {
  dismissedUpdate = data?.update?.version || "";
  try {
    localStorage.setItem(dismissedUpdateKey, dismissedUpdate);
  } catch {
    // Keep the dismissal in memory for this tab.
  }
  renderUpdate();
  $("open-settings").focus();
}

$("check-updates").onclick = async () => {
  if ($("check-updates").getAttribute("aria-disabled") === "true") return;
  updateRequestPending = true;
  updateRequestFailed = false;
  renderUpdate();
  try {
    await command("check_updates", {}, 10000);
  } catch {
    updateRequestFailed = true;
  } finally {
    updateRequestPending = false;
    renderUpdate();
  }
};
$("dismiss-update").onclick = dismissUpdate;
$("update-popup-link").onclick = dismissUpdate;
$("update-popup").addEventListener("keydown", (event) => {
  if (event.key === "Escape") dismissUpdate();
});
window.addEventListener("storage", (event) => {
  if (event.key !== dismissedUpdateKey) return;
  dismissedUpdate = event.newValue || "";
  renderUpdate();
});

$("close-settings").onclick = () => closeSettings().catch(showError);
$("settings-dialog").oncancel = (event) => {
  event.preventDefault();
  closeSettings().catch(showError);
};
$("reload-settings").onclick = async () => {
  if (await confirmAction(t("discardTitle"), t("discardMessage")))
    openSettings();
};
function updateDraft(event) {
  const input = event.target,
    key = input.dataset.setting;
  if (key)
    draft[key] =
      input.type === "checkbox"
        ? input.checked
        : input.type === "number"
          ? input.valueAsNumber
          : input.value;
  if (input.id === "queue-limit")
    draft.send_queue_limit_bytes = Math.round(
      Number(input.value) * Number($("queue-unit").value),
    );
  if (
    key === "send_queue_mode" &&
    input.value === "auto" &&
    (!Number.isInteger(draft.send_queue_limit_bytes) ||
      draft.send_queue_limit_bytes < 32768 ||
      draft.send_queue_limit_bytes > 67108864)
  ) {
    draft.send_queue_limit_bytes = baseline.send_queue_limit_bytes;
    $("queue-limit").value =
      draft.send_queue_limit_bytes / Number($("queue-unit").value);
  }
  updateSettingsState();
}
$("settings-form").addEventListener("input", updateDraft);
$("settings-form").addEventListener("change", updateDraft);
$("queue-unit").onchange = () => {
  $("queue-limit").value =
    draft.send_queue_limit_bytes / Number($("queue-unit").value);
  updateSettingsState();
};
$("settings-form").onsubmit = async (event) => {
  event.preventDefault();
  updateSettingsState();
  if ($("apply-settings").disabled) return;
  const next = clone(draft),
    confirmed = interrupts(next);
  if (
    confirmed &&
    !(await confirmAction(
      t("reconnectTitle"),
      t(data.application.mode === "host" ? "hostReconnect" : "clientReconnect"),
    ))
  )
    return;
  applying = true;
  updateSettingsState();
  try {
    await command("apply", {
      config: next,
      revision: settingsRevision,
      confirmed,
    });
    $("settings-dialog").close();
    notify(t("saved"));
  } catch (error) {
    showError(error);
  } finally {
    applying = false;
    if ($("settings-dialog").open) updateSettingsState();
  }
};
document.querySelectorAll("[data-tab]").forEach((button) => {
  button.onclick = () => {
    document.querySelectorAll("[data-tab]").forEach((tab) => {
      const active = tab === button;
      tab.setAttribute("aria-selected", String(active));
      tab.tabIndex = active ? 0 : -1;
      $("settings-" + tab.dataset.tab).hidden = !active;
    });
    document.querySelector(".settings-content").scrollTop = 0;
  };
  button.onkeydown = (event) => {
    if (!["ArrowLeft", "ArrowRight", "Home", "End"].includes(event.key)) return;
    event.preventDefault();
    const tabs = [...document.querySelectorAll("[data-tab]")],
      index = tabs.indexOf(button);
    const next =
      event.key === "Home"
        ? 0
        : event.key === "End"
          ? tabs.length - 1
          : (index + (event.key === "ArrowRight" ? 1 : -1) + tabs.length) %
            tabs.length;
    tabs[next].click();
    tabs[next].focus();
  };
});
$("language-button").onclick = () => {
  const open = $("language-menu").hidden;
  $("language-menu").hidden = !open;
  $("language-button").setAttribute("aria-expanded", String(open));
  if (open) $("language-menu").querySelector("button").focus();
};
document.querySelectorAll("[data-language]").forEach((button) => {
  button.onclick = async () => {
    $("language-menu").hidden = true;
    $("language-button").setAttribute("aria-expanded", "false");
    $("language-button").focus();
    if (!data) return;
    try {
      await command("apply", {
        config: { ...data.config, language: button.dataset.language },
        revision: data.config_revision,
      });
    } catch (error) {
      showError(error);
    }
  };
});
document.addEventListener("click", (event) => {
  if (!event.target.closest(".language-picker")) {
    $("language-menu").hidden = true;
    $("language-button").setAttribute("aria-expanded", "false");
  }
});
document.addEventListener("keydown", (event) => {
  if (event.key === "Escape" && !$("language-menu").hidden) {
    $("language-menu").hidden = true;
    $("language-button").setAttribute("aria-expanded", "false");
    $("language-button").focus();
  }
});
document.querySelectorAll("[data-copy]").forEach((button) => {
  const value = $(button.dataset.copy === "lobby" ? "lobby-id" : "endpoint");
  let feedbackTimer;
  let latestAttempt = 0;
  button.onclick = async () => {
    const attempt = ++latestAttempt;
    const copiedText = value.textContent;
    const announcement = $("copy-announcement");
    clearTimeout(feedbackTimer);
    button.classList.remove("is-copied");
    announcement.textContent = "";
    try {
      await navigator.clipboard.writeText(copiedText);
    } catch {
      if (attempt === latestAttempt && view === "lobby") notify(t("copyFailed"));
      return;
    }
    if (
      attempt !== latestAttempt ||
      view !== "lobby" ||
      value.textContent !== copiedText
    )
      return;
    button.classList.add("is-copied");
    announcement.textContent = t("copied");
    feedbackTimer = setTimeout(() => button.classList.remove("is-copied"), 1400);
  };
});
$("players").onclick = async (event) => {
  const button = event.target.closest("[data-kick]");
  if (!button) return;
  if (await confirmAction(t("kickTitle"), t("kickMessage"))) {
    button.disabled = true;
    try {
      await command("kick", { lobby_id: button.dataset.kick });
    } catch (error) {
      showError(error);
    } finally {
      button.disabled = false;
    }
  }
};

function updateLogState() {
  const busy = nativeLogBusy || data?.log_operation_busy;
  $("logs-status").textContent = t(
    !connectedUI
      ? "offline"
      : busy
        ? "logsWorking"
        : logPaused
          ? "logsPaused"
          : !logFollow
            ? "logsReading"
            : "logsLive",
  );
  $("logs-status").dataset.paused = String(logPaused || !connectedUI || busy);
  $("logs-pause-label").textContent = t(logPaused ? "logsResume" : "logsPause");
  $("logs-pause").setAttribute("aria-pressed", String(logPaused));
  $("logs-filename").textContent = logFilename;
  $("logs-empty").hidden = logBytes > 0;
  $("logs-empty").textContent = t(logFilename ? "logsEmpty" : "logsLoading");
  $("logs-truncated").hidden = !logTruncated;
  const error = logActionError || logReadError;
  $("logs-error").hidden = !error;
  $("logs-error").textContent = error ? t(error) : "";
  $("logs-action-status").hidden = !logActionNotice;
  $("logs-action-status").textContent = logActionNotice
    ? t(logActionNotice)
    : "";
  for (const id of ["logs-copy", "logs-save"])
    $(id).disabled = !!busy || !connectedUI || !logFilename || !!logReadError;
}
function stopLogPolling() {
  clearTimeout(logTimer);
  logSequence++;
  logController?.abort();
  logController = null;
}
function appendLogChunk(chunk) {
  const viewport = $("logs-viewport");
  if (chunk.reset) {
    $("logs-text").replaceChildren();
    logSegments.length = 0;
    logBytes = 0;
    logTruncated = false;
  }
  if (chunk.text) {
    const node = document.createTextNode(chunk.text);
    const bytes = logEncoder.encode(chunk.text).length;
    $("logs-text").append(node);
    logSegments.push({ node, bytes });
    logBytes += bytes;
  }
  while (logBytes > 1048576 && logSegments.length) {
    const { node, bytes } = logSegments.shift();
    const height = viewport.scrollHeight,
      top = viewport.scrollTop;
    node.remove();
    logBytes -= bytes;
    if (!logFollow)
      viewport.scrollTop = Math.max(0, top - (height - viewport.scrollHeight));
    logTruncated = true;
  }
  logTruncated ||= chunk.truncated;
  logCursor = chunk.next_cursor;
  logFilename = chunk.filename;
  if (logFollow) viewport.scrollTop = viewport.scrollHeight;
}
async function pollLogs() {
  if (!$("logs-dialog").open || logPaused || document.hidden || logController)
    return;
  const sequence = ++logSequence;
  const controller = new AbortController();
  logController = controller;
  try {
    const chunk = await fetchJSON(
      logCursor
        ? `/api/logs?cursor=${encodeURIComponent(logCursor)}`
        : "/api/logs",
      {
        headers: { "X-Steam-Tunnel-Token": token },
        signal: AbortSignal.any([controller.signal, AbortSignal.timeout(6000)]),
      },
    );
    if (sequence !== logSequence || logPaused || !$("logs-dialog").open) return;
    appendLogChunk(chunk);
    logReadError = "";
  } catch (error) {
    if (sequence !== logSequence || controller.signal.aborted) return;
    if (error.code === "invalid_control_token") {
      try {
        const boot = await fetchJSON("/api/bootstrap");
        acceptBootstrap(boot);
      } catch {
        logReadError = "offline";
      }
    } else logReadError = texts[error.code] ? error.code : "log_read_failed";
  } finally {
    if (sequence === logSequence) {
      logController = null;
      updateLogState();
      if ($("logs-dialog").open && !logPaused && !document.hidden)
        logTimer = setTimeout(pollLogs, 500);
    }
  }
}
$("open-logs").onclick = () => {
  if (!data) return;
  stopLogPolling();
  logCursor = "";
  logPaused = false;
  logFollow = true;
  logReadError = logActionError = "";
  $("logs-dialog").showModal();
  updateLogState();
  pollLogs();
};
$("close-logs").onclick = () => $("logs-dialog").close();
$("logs-dialog").addEventListener("close", () => {
  stopLogPolling();
  $("open-logs").focus();
});
$("logs-pause").onclick = () => {
  logPaused = !logPaused;
  stopLogPolling();
  if (!logPaused) {
    logCursor = "";
    logFollow = true;
    pollLogs();
  }
  updateLogState();
};
$("logs-latest").onclick = () => {
  stopLogPolling();
  logPaused = false;
  logFollow = true;
  logCursor = "";
  $("logs-viewport").scrollTop = $("logs-viewport").scrollHeight;
  updateLogState();
  pollLogs();
};
$("logs-viewport").addEventListener("scroll", () => {
  const viewport = $("logs-viewport");
  logFollow =
    viewport.scrollHeight - viewport.scrollTop - viewport.clientHeight < 24;
  updateLogState();
});
document.addEventListener("selectionchange", () => {
  const selection = document.getSelection();
  if (
    $("logs-dialog").open &&
    selection &&
    !selection.isCollapsed &&
    $("logs-text").contains(selection.anchorNode)
  ) {
    logPaused = true;
    stopLogPolling();
    updateLogState();
  }
});
document.addEventListener("visibilitychange", () => {
  stopLogPolling();
  if (!document.hidden) pollLogs();
});
async function runLogAction(action) {
  nativeLogBusy = true;
  logActionNotice = "";
  logActionError = "";
  updateLogState();
  try {
    const operation = await command(action, {}, 0);
    if (operation.state !== "cancelled") {
      logActionNotice = action === "copy_logs" ? "logsCopied" : "logsSaved";
      if (!$("logs-dialog").open) notify(t(logActionNotice));
    }
  } catch (error) {
    logActionError = texts[error.code] ? error.code : "log_operation_failed";
    if (!$("logs-dialog").open) notify(t(logActionError));
  } finally {
    nativeLogBusy = false;
    updateLogState();
  }
}
$("logs-copy").onclick = () => runLogAction("copy_logs");
$("logs-save").onclick = () => runLogAction("save_logs");

localize();
(async () => {
  try {
    const boot = await fetchJSON("/api/bootstrap");
    connectedUI = true;
    acceptBootstrap(boot);
    populateSetup();
  } catch (error) {
    showError(error);
  }
  poll();
})();
