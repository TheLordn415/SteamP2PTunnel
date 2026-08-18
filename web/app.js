const byId = (id) => document.getElementById(id);

const setText = (node, value) => {
    node.textContent = value;
};

const formatBytes = (value) => {
    if (value < 1024) {
        return `${value} B`;
    }
    if (value < 1048576) {
        return `${(value / 1024).toFixed(1)} KiB`;
    }
    return `${(value / 1048576).toFixed(1)} MiB`;
};

const formatQuality = (value) => value == null ? "—" : `${Math.round(value * 100)}%`;

const stateLabels = {
    lobby_only: "В Lobby",
    connecting: "Подключение",
    connected: "Подключён",
    active: "Активен",
    disconnected: "Отключён",
    kicked: "Исключён",
};

const channelStateLabels = {
    disabled: "выкл",
    idle: "ожидание",
    opening: "открытие",
    active: "активен",
    error: "ошибка",
};

const pendingKicks = new Set();

const appendCell = (row, value, className = "") => {
    const cell = document.createElement("td");
    cell.className = className;
    setText(cell, value);
    row.append(cell);
    return cell;
};

const renderPlayer = (player, canManage) => {
    const row = document.createElement("tr");
    const identity = document.createElement("td");
    const name = document.createElement("div");
    name.className = "name";
    setText(name, player.nickname || "unknown");
    const steamId = document.createElement("div");
    steamId.className = "steamid";
    setText(steamId, player.steam_id);
    identity.append(name, steamId);
    row.append(identity);

    appendCell(row, player.host ? "Host" : "Client");
    const stateCell = appendCell(row, "");
    const badge = document.createElement("span");
    badge.className = `badge ${player.connection_state}`;
    setText(badge, stateLabels[player.connection_state] || player.connection_state);
    stateCell.append(badge);
    const channels = document.createElement("div");
    channels.className = "steamid";
    setText(
        channels,
        `TCP: ${channelStateLabels[player.tcp_state] || player.tcp_state}; ` +
        `UDP: ${channelStateLabels[player.udp_state] || player.udp_state}`,
    );
    stateCell.append(channels);
    appendCell(row, player.ping_ms == null ? "—" : `${player.ping_ms} ms`, "ping");
    appendCell(row, formatQuality(player.local_connection_quality));
    const trafficCell = appendCell(
        row,
        `Σ ${formatBytes(player.bytes_sent)} / ${formatBytes(player.bytes_received)}`,
    );
    const trafficDetails = document.createElement("div");
    trafficDetails.className = "steamid";
    setText(
        trafficDetails,
        `TCP ${formatBytes(player.tcp_bytes_sent)} / ${formatBytes(player.tcp_bytes_received)}; ` +
        `UDP ${formatBytes(player.udp_bytes_sent)} / ${formatBytes(player.udp_bytes_received)} ` +
        `(${player.udp_datagrams_sent}/${player.udp_datagrams_received}, drops ${player.udp_dropped_datagrams})`,
    );
    trafficCell.append(trafficDetails);
    appendCell(
        row,
        player.pending_reliable_bytes == null
            ? "—"
            : `R ${formatBytes(player.pending_reliable_bytes)} / U ${formatBytes(player.pending_unreliable_bytes || 0)}`,
    );
    if (canManage) {
        const actions = appendCell(row, "", "actions");
        if (player.host || player.connection_state === "kicked") {
            setText(actions, "—");
        } else {
            const button = document.createElement("button");
            button.type = "button";
            button.className = "kick-button";
            button.disabled = pendingKicks.has(player.steam_id);
            setText(button, button.disabled ? "Исключение…" : "Кикнуть");
            button.setAttribute("aria-label", `Исключить ${player.nickname || player.steam_id}`);
            button.addEventListener("click", () => kickPlayer(player, button));
            actions.append(button);
        }
    }
    return row;
};

const render = (data) => {
    setText(byId("mode"), data.application.mode);
    setText(byId("tunnel"), data.application.tunnel_type.toUpperCase());
    setText(byId("lobby"), data.lobby.id === "0" ? "—" : data.lobby.id);
    setText(byId("session"), data.lobby.session_status);

    const canManage = data.application.mode === "host";
    byId("actions-header").hidden = !canManage;
    const players = byId("players");
    players.replaceChildren(...data.players.map((player) => renderPlayer(player, canManage)));
    byId("empty").hidden = data.players.length !== 0;
    setText(
        byId("health"),
        `Обновлено ${new Date(data.generated_at_unix_ms).toLocaleTimeString()}`,
    );
    byId("health").className = "";
    byId("dot").classList.remove("error");
};

const kickPlayer = async (player, button) => {
    const label = player.nickname || player.steam_id;
    if (!window.confirm(`Исключить ${label} из Lobby и закрыть его туннель?`)) {
        return;
    }

    pendingKicks.add(player.steam_id);
    button.disabled = true;
    setText(button, "Исключение…");
    try {
        const response = await fetch(`/api/players/${player.steam_id}/kick`, {
            method: "POST",
            headers: {"X-Steam-Tunnel-Control": "kick"},
        });
        if (!response.ok) {
            const details = await response.json().catch(() => ({}));
            throw new Error(details.error || `HTTP ${response.status}`);
        }
        setText(byId("health"), `Команда кика для ${label} принята`);
        await refresh();
    } catch (error) {
        pendingKicks.delete(player.steam_id);
        button.disabled = false;
        setText(button, "Кикнуть");
        window.alert(`Не удалось исключить игрока: ${error.message}`);
    }
};

const refresh = async () => {
    try {
        const response = await fetch("/api/status", {cache: "no-store"});
        if (!response.ok) {
            throw new Error(`HTTP ${response.status}`);
        }
        render(await response.json());
    } catch (error) {
        setText(byId("health"), "Нет данных");
        byId("health").className = "error-text";
        byId("dot").classList.add("error");
    }
};

refresh();
setInterval(refresh, 1000);
