/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Security = (() => {
    const panel = document.getElementById("securityPanel");
    const ru = document.documentElement.lang.startsWith("ru");
    const text = (en, russian) => ru ? russian : en;
    const title = text("Security", "Защита");
    document.getElementById("securityTabButton").textContent = title;
    const clock = new Intl.DateTimeFormat(ru ? "ru" : "en-GB", {
        day: "2-digit", month: "short", hour: "2-digit", minute: "2-digit", second: "2-digit"
    });
    const date = seconds => Number.isFinite(seconds) ? clock.format(seconds * 1000) : "—";
    const size = bytes => Number.isFinite(bytes) ? window.qBittorrent.Misc.friendlyUnit(bytes, false) : "—";
    const names = new Map([
        ["webui", "WebUI"], ["nginx", "nginx"], ["apache", "Apache"], ["caddy", "Caddy"], ["ssh", "SSH"],
        ["ok", text("Available", "Доступен")], ["missing", text("Missing", "Не найден")],
        ["unreadable", text("Unreadable", "Нет доступа")], ["off", text("Off", "Выключен")],
        ["pending", text("Waiting", "Ожидание")], ["ready", text("Ready", "Готов")],
        ["error", text("Error", "Ошибка")], ["blocked", text("Blocked", "Заблокирован")],
        ["unblocked", text("Unblocked", "Разблокирован")], ["detected", text("Detected", "Обнаружено")],
        ["http_flood", text("HTTP flood", "Поток HTTP-запросов")],
        ["web_bruteforce", text("Web login attempts", "Подбор пароля WebUI")],
        ["ssh_bruteforce", text("SSH login attempts", "Подбор пароля SSH")],
        ["vulnerability_scan", text("Vulnerability scan", "Сканирование уязвимостей")],
        ["403_threshold", text("Repeated HTTP 403", "Серия ошибок 403")],
        ["manual_block", text("Manual block", "Ручная блокировка")],
        ["manual_unblock", text("Manual unblock", "Ручная разблокировка")]
    ]);
    const name = key => names.get(key) ?? key ?? "—";
    const add = (parent, tag, value, className = "") => {
        const node = document.createElement(tag);
        node.className = className;
        node.textContent = value ?? "";
        parent.append(node);
        return node;
    };

    const header = add(panel, "div", "", "securityHeader");
    add(header, "h2", title);
    const mode = add(header, "span");
    const search = add(header, "input");
    search.type = "search";
    search.placeholder = text("Filter by IP address", "Фильтр по IP-адресу");
    search.setAttribute("aria-label", search.placeholder);
    search.autocomplete = "off";
    search.maxLength = 64;
    const status = add(panel, "p");
    status.setAttribute("role", "status");
    const message = add(panel, "p");
    message.id = "securityFeedback";
    message.setAttribute("role", "status");
    const counters = add(panel, "dl", "", "securityMetrics");
    const requests = text("Requests", "Запросы");
    const failures = text("Failed logins", "Ошибки входа");
    const alerts = text("Incidents", "Инциденты");
    const blocks = text("Active blocks", "Активные блокировки");
    const source = text("Source", "Источник");
    const time = text("Time", "Время");
    const action = text("Action", "Действие");
    const metrics = [
        ["requests", requests], ["errors_403", "HTTP 403"], ["auth_failures", failures],
        ["alerts_count", alerts], ["banned", blocks], ["bytes_sent", text("Sent · external logs", "Отдано · внешние журналы")]
    ].map(([key, heading]) => {
        const item = add(counters, "div");
        add(item, "dt", heading);
        return [key, add(item, "dd", "—")];
    });

    const sections = add(panel, "div", "", "securitySections");
    const table = (heading, columns) => {
        const section = add(sections, "section");
        add(section, "h3", heading);
        const wrapper = add(section, "div");
        const node = add(wrapper, "table");
        node.setAttribute("aria-label", heading);
        const row = node.createTHead().insertRow();
        for (const column of columns)
            add(row, "th", column).scope = "col";
        const body = node.createTBody();
        const empty = add(section, "p");
        let previous;
        return (items, render, emptyText) => {
            const snapshot = JSON.stringify(items);
            if (previous === snapshot)
                return;
            previous = snapshot;
            const focused = body.contains(document.activeElement) ? document.activeElement.dataset.ip : null;
            const rows = document.createDocumentFragment();
            for (const item of items) {
                const record = add(rows, "tr");
                render(record, item);
                for (const [index, field] of [...record.children].entries())
                    field.dataset.label = columns[index];
            }
            body.replaceChildren(rows);
            wrapper.hidden = items.length === 0;
            empty.textContent = wrapper.hidden ? emptyText : "";
            if (focused !== null)
                [...body.querySelectorAll("button")].find(button => button.dataset.ip === focused)?.focus({ preventScroll: true });
        };
    };
    const showSources = table(text("Sources", "Источники"), [source, text("State", "Состояние"), text("Parsed", "Прочитано"), text("Invalid", "Ошибки")]);
    const showBlocks = table(blocks, ["IP", text("Until", "До"), text("Reason", "Причина"), action]);
    const showAlerts = table(alerts, [time, source, "IP", text("Event", "Событие"), action]);
    const showIps = table(text("IP addresses", "IP-адреса"), ["IP", requests, "HTTP 403", failures, text("Last seen", "Последний запрос"), action]);
    const showRecent = table(text("Recent events", "Последние события"), [time, source, "IP", text("Method", "Метод"), text("Path", "Путь"), text("Status", "Код"), text("Sent", "Отдано")]);
    const cell = (row, value) => add(row, "td", value ?? "—");
    let scope = "WebUI";
    const addressAction = (row, ip, blocked, trusted = false) => {
        if (trusted || (typeof ip !== "string") || (ip === "")) {
            cell(row, trusted ? text("Trusted", "Доверенный") : "—");
            return;
        }
        const label = blocked ? text("Unblock", "Разблокировать") : text("Block", "Заблокировать");
        const button = add(add(row, "td"), "button", label);
        button.type = "button";
        button.dataset.ip = ip;
        button.dataset.action = blocked ? "unblock" : "block";
        button.setAttribute("aria-label", `${label} ${ip}`);
    };
    const renderInfo = (info) => {
        const automatic = info.auto_block ? text("On", "Вкл.") : text("Off", "Выкл.");
        scope = (info.firewall === "ready") ? text("WebUI and system filter", "WebUI и системный фильтр") : text("WebUI only", "только WebUI");
        mode.textContent = text(`Auto-block · ${automatic}   |   Firewall · ${name(info.firewall)}`, `Автоблокировка · ${automatic}   |   Системный фильтр · ${name(info.firewall)}`);
        status.textContent = text(`Blocks apply to ${scope}.`, `Область блокировок — ${scope}.`);
        if (search.value.trim() !== "")
            status.textContent += text(" The block list shows all addresses.", " Список блокировок показывает все адреса.");
        for (const [key, node] of metrics)
            node.textContent = (key === "bytes_sent") ? size(info[key]) : (info[key] ?? "—");

        const noData = text("No data", "Нет данных");
        const noMatch = text("No matching events", "Нет подходящих событий");
        showSources(info.sources ?? [], (row, item) => {
            cell(row, name(item.name));
            cell(row, name(item.state)).dataset.state = item.state;
            cell(row, item.parsed);
            cell(row, item.invalid);
        }, noData);
        showBlocks(info.blocks ?? [], (row, item) => {
            cell(row, item.ip);
            cell(row, date(item.until));
            cell(row, name(item.kind));
            addressAction(row, item.ip, true);
        }, text("No active blocks", "Активных блокировок нет"));
        showAlerts(info.alerts ?? [], (row, item) => {
            cell(row, date(item.time));
            cell(row, name(item.source));
            cell(row, item.ip);
            cell(row, name(item.kind));
            cell(row, name(item.action)).dataset.state = item.action;
        }, noMatch);
        showIps(info.ips ?? [], (row, item) => {
            cell(row, item.ip);
            cell(row, item.requests);
            cell(row, item.errors_403);
            cell(row, item.auth_failures);
            cell(row, date(item.last_seen));
            addressAction(row, item.ip, item.blocked, item.trusted);
        }, text("No matching addresses", "Подходящих адресов нет"));
        showRecent(info.recent ?? [], (row, item) => {
            cell(row, date(item.time));
            cell(row, name(item.source));
            cell(row, item.ip);
            cell(row, item.method);
            cell(row, item.path).className = "securityPath";
            cell(row, item.status);
            cell(row, size(item.size));
        }, noMatch);
    };

    let timer;
    let searchTimer;
    let reading = null;
    let writing = false;
    let pending = null;
    const visible = () => !panel.classList.contains("invisible") && !document.hidden;
    const request = async (endpoint, options) => {
        const response = await fetch(`api/v2/security/${endpoint}`, options);
        if (!response.ok) {
            const detail = (await response.text()).trim().slice(0, 250);
            throw new Error(`HTTP ${response.status} ${detail}`);
        }
        return response.json();
    };
    const refresh = async () => {
        if (!visible() || (reading !== null) || writing)
            return;

        if (pending !== null) {
            const { command, ip } = pending;
            pending = null;
            writing = true;
            message.className = "";
            message.textContent = text("Applying…", "Применяем…");
            try {
                if (command === "block") {
                    const { ban_seconds: seconds } = await window.qBittorrent.Panel.request("panel/settings");
                    if (!Number.isInteger(seconds) || (seconds < 60) || (seconds > 900))
                        throw new Error(text("Invalid block duration", "Недопустимый срок блокировки"));
                    const duration = (seconds % 60 === 0) ? (seconds / 60) + text(" min", " мин") : seconds + text(" s", " с");
                    if (!visible() || !confirm(text(`Block ${ip} for ${duration}?\n${scope}`, `Заблокировать ${ip} на ${duration}?\n${scope}`))) {
                        message.textContent = "";
                        if (visible())
                            timer = setTimeout(refresh, 3000);
                        return;
                    }
                }
                const result = await request(command, {
                    method: "POST",
                    body: new URLSearchParams({ ip }),
                    signal: AbortSignal.timeout(12000)
                });
                if (result.ok !== true)
                    throw new Error(text("Action rejected", "Действие отклонено"));
                message.textContent = `${ip} · ${name((command === "block") ? "blocked" : "unblocked")}`;
            }
            catch (error) {
                message.className = "securityError";
                message.textContent = `${ip} · ${error.message}`;
            }
            finally {
                writing = false;
                sections.inert = false;
            }
            if (!visible())
                return;
        }

        reading = new AbortController();
        const signal = reading.signal;
        const query = search.value.trim();
        const started = Date.now();
        try {
            const suffix = (query === "") ? "" : `?${new URLSearchParams({ q: query })}`;
            const info = await request(`info${suffix}`, {
                cache: "no-store",
                signal: AbortSignal.any([signal, AbortSignal.timeout(12000)])
            });
            signal.throwIfAborted();
            renderInfo(info);
            status.className = "";
        }
        catch (error) {
            if (!signal.aborted) {
                status.className = "securityError";
                status.textContent = `${text("Update failed", "Ошибка обновления")} · ${error.message}`;
            }
        }
        finally {
            reading = null;
            if (visible()) {
                const delay = signal.aborted ? 0 : Math.max(1000, 3000 - (Date.now() - started));
                timer = setTimeout(refresh, delay);
            }
        }
    };
    const restart = () => {
        clearTimeout(searchTimer);
        clearTimeout(timer);
        reading?.abort();
        if (visible()) {
            void refresh();
        }
        else if (pending !== null) {
            pending = null;
            sections.inert = false;
        }
    };
    sections.addEventListener("click", (event) => {
        const button = event.target.closest("button[data-action]");
        if ((button === null) || writing || (pending !== null))
            return;
        const { ip, action: command } = button.dataset;
        pending = { command, ip };
        sections.inert = true;
        restart();
    });
    search.addEventListener("input", (_event) => {
        clearTimeout(searchTimer);
        searchTimer = setTimeout(restart, 300);
    });
    document.addEventListener("visibilitychange", (_event) => restart());
    const setActive = (active) => {
        panel.classList.toggle("invisible", !active);
        if (active && (status.textContent === ""))
            status.textContent = text("Loading…", "Загрузка…");
        restart();
    };
    return Object.freeze({ setActive });
})();
