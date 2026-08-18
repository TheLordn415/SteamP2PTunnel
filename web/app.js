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
};

const appendCell = (row, value, className = "") => {
    const cell = document.createElement("td");
    cell.className = className;
    setText(cell, value);
    row.append(cell);
    return cell;
};

const renderPlayer = (player) => {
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
    appendCell(row, player.ping_ms == null ? "—" : `${player.ping_ms} ms`, "ping");
    appendCell(row, formatQuality(player.local_connection_quality));
    appendCell(row, `${formatBytes(player.bytes_sent)} / ${formatBytes(player.bytes_received)}`);
    appendCell(
        row,
        player.pending_reliable_bytes == null ? "—" : formatBytes(player.pending_reliable_bytes),
    );
    return row;
};

const render = (data) => {
    setText(byId("mode"), data.application.mode);
    setText(byId("tunnel"), data.application.tunnel_type.toUpperCase());
    setText(byId("lobby"), data.lobby.id === "0" ? "—" : data.lobby.id);
    setText(byId("session"), data.lobby.session_status);

    const players = byId("players");
    players.replaceChildren(...data.players.map(renderPlayer));
    byId("empty").hidden = data.players.length !== 0;
    setText(
        byId("health"),
        `Обновлено ${new Date(data.generated_at_unix_ms).toLocaleTimeString()}`,
    );
    byId("health").className = "";
    byId("dot").classList.remove("error");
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
