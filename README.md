<p align="center">
  <img src="./web/assets/logo.png" width="136" height="136" alt="Steam P2P Tunnel icon">
</p>
<h1 align="center">Steam P2P Tunnel</h1>
<p align="center">
  <img src="https://img.shields.io/badge/Language-C%2B%2B20-2563eb?style=plastic" alt="Language: C++20">
  <img src="https://img.shields.io/badge/Version-0.4.2-8250df?style=plastic" alt="Version: 0.4.2">
  <img src="https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-147d71?style=plastic" alt="Platform: Windows 10/11 x64">
</p>
<p align="center">
  <a href="https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/0.4.2"><img src="https://img.shields.io/badge/Release-0.4.2-24292f?style=for-the-badge&amp;logo=github" alt="View release 0.4.2"></a>
  <a href="https://github.com/TheLordn415/SteamP2PTunnel/releases/download/0.4.2/Steam-P2P-Tunnel-0.4.2-windows-x64-setup.exe"><img src="https://img.shields.io/badge/Download-Windows%20Installer-2563eb?style=for-the-badge" alt="Download Windows installer (.exe)"></a>
  <a href="https://github.com/TheLordn415/SteamP2PTunnel/releases/download/0.4.2/Steam-P2P-Tunnel-0.4.2-windows-x64-portable.zip"><img src="https://img.shields.io/badge/Download-Portable%20ZIP-147d71?style=for-the-badge" alt="Download portable ZIP"></a>
</p>
<p align="center">
  <a href="#english">English</a> · <a href="#русский">Русский</a>
</p>

## English

Steam P2P Tunnel lets friends connect to a game server or other TCP/UDP service you run on your PC. It carries traffic through SteamNetworkingSockets without requiring a public IP address or router port forwarding. The Windows app runs in the system tray and is controlled from a local page in your browser.

- **Play together.** Host a friends-only or invitation-only Steam lobby. The tunnel supports TCP, UDP, and both at once.
- **Manage the session.** View players, latency, and traffic. Change settings or open the live log from the browser. Closing the tab leaves the tunnel running.

### Quick start

1. On both PCs, sign in to Steam and run `steam-tunnel.exe` from the same version of the Windows package. Keep the files from the package together.
2. On the host PC, start the game server. Choose **Host**, enter the server port and protocol, and create a lobby. Share its Lobby ID with a Steam friend or send them a Steam invite. An invitation-only lobby requires a Steam invite.
3. On the client PC, choose **Client** and join with the Lobby ID, or accept the Steam invite while the app is running. Copy the local address shown after connecting, such as `127.0.0.1:25566`, and enter it in the game on the client PC.

This is a Windows x64 prototype that uses Steam AppID `480` (Spacewar).

**Build and setup.** Run `build.bat` to build the Windows package, then `build-installer.bat` to create an installer with Inno Setup. The full guide is currently in Russian. [Build instructions](USER-GUIDE.md#сборка) · [Installer](USER-GUIDE.md#установщик-windows) · [Full guide (Russian)](USER-GUIDE.md)

## Русский

Steam P2P Tunnel позволяет друзьям подключаться к игровому серверу или другому TCP/UDP-сервису на вашем компьютере. Трафик идёт через SteamNetworkingSockets без публичного IP и проброса портов на роутере. Приложение работает в трее Windows, а управление открывается на локальной странице в браузере.

- **Совместная игра.** Создайте лобби для друзей или по приглашению Steam. Туннель поддерживает TCP, UDP и оба протокола одновременно.
- **Управление сессией.** В браузере видны участники, задержка и трафик. Там же можно изменить настройки и открыть журнал. Закрытие вкладки оставляет туннель запущенным.

### Быстрый запуск

1. Войдите в Steam на обоих компьютерах и запустите `steam-tunnel.exe` из одной и той же версии сборки Windows. Храните файлы поставки вместе.
2. На компьютере хоста запустите игровой сервер. Выберите **«Хост»**, введите порт сервера и выберите протокол. Создайте лобби и передайте другу Lobby ID или отправьте приглашение Steam. Для закрытого лобби приглашение обязательно.
3. На компьютере клиента выберите **«Клиент»** и подключитесь по Lobby ID или примите приглашение Steam при запущенном приложении. Скопируйте локальный адрес, который появится после подключения, например `127.0.0.1:25566`, и введите его в игре на компьютере клиента.

Это прототип для Windows x64 на Steam AppID `480` (Spacewar).

**Сборка и настройки.** Запустите `build.bat` для сборки Windows. Затем выполните `build-installer.bat`, чтобы создать установщик через Inno Setup. [Инструкция по сборке](USER-GUIDE.md#сборка) · [Установщик](USER-GUIDE.md#установщик-windows) · [Подробное руководство](USER-GUIDE.md)
