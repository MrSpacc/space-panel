/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Monitoring = (() => {
    const panel = document.getElementById("monitoringPanel");
    const language = document.documentElement.lang.replaceAll("_", "-");
    const locale = /^[a-z]{2,3}(?:-[a-z0-9]{2,8})*$/iu.test(language) ? language : "en";
    const label = (en, ru) => locale.startsWith("ru") ? ru : en;
    const title = label("Monitoring", "Мониторинг");
    document.getElementById("monitoringTabButton").textContent = title;

    const element = (parent, tag, text = "", className = "") => {
        const node = document.createElement(tag);
        node.className = className;
        node.textContent = text;
        parent.append(node);
        return node;
    };
    const number = new Intl.NumberFormat(locale, { maximumFractionDigits: 2 });
    const dateTime = new Intl.DateTimeFormat(locale, { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit", second: "2-digit" });
    const count = value => Number.isFinite(value) ? number.format(value) : "—";
    const percent = value => Number.isFinite(value) ? `${count(value)}%` : "—";
    const size = (value, rate = false) => Number.isFinite(value) ? window.qBittorrent.Misc.friendlyUnit(Math.round(value), rate) : "—";
    const speed = value => size(value, true);
    const ranges = [
        { key: "1h", text: label("1 h", "1 ч"), duration: 3600 },
        { key: "24h", text: label("24 h", "24 ч"), duration: 86400 },
        { key: "31d", text: label("31 days", "31 день"), duration: 2678400 }
    ];
    let range = ranges[0];
    let history = null;
    let current = null;

    const header = element(panel, "div", "", "monitorHeader");
    element(header, "h2", title);
    const timestamp = element(header, "span");
    const controls = element(header, "div");
    for (const option of ranges) {
        const button = element(controls, "button", option.text);
        button.type = "button";
        button.setAttribute("aria-pressed", String(range === option));
        button.addEventListener("click", (_event) => {
            if (range === option)
                return;
            controls.querySelector('[aria-pressed="true"]').setAttribute("aria-pressed", "false");
            button.setAttribute("aria-pressed", "true");
            range = option;
            history = null;
            renderCharts();
            restart();
        });
    }
    const status = element(panel, "div", "", "monitorStatus");
    status.setAttribute("role", "status");
    const grid = element(panel, "div", "", "monitorCharts");

    const chart = (heading, keys, format, maximum = null, unit = "") => {
        const box = element(grid, "section");
        const values = element(box, "div", "", "monitorValues");
        const labels = keys.map((key, index) => {
            const item = element(values, "div");
            element(item, "h3", heading[index]);
            return element(item, "strong");
        });
        const plot = element(box, "div", "", "monitorPlot");
        plot.tabIndex = 0;
        plot.setAttribute("role", "group");
        plot.setAttribute("aria-label", heading.join(", "));
        const ticks = [0, 1, 2].map(() => element(plot, "span"));
        const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
        svg.setAttribute("viewBox", "0 0 1000 100");
        svg.setAttribute("preserveAspectRatio", "none");
        svg.setAttribute("aria-hidden", "true");
        plot.append(svg);
        const paths = keys.map(() => {
            const path = document.createElementNS(svg.namespaceURI, "path");
            svg.append(path);
            return path;
        });
        const axis = element(plot, "div", "", "monitorAxis");
        const empty = element(plot, "div", "", "monitorEmpty");
        const marker = element(plot, "div", "", "monitorMarker");
        const tip = element(marker, "div");
        tip.setAttribute("aria-live", "polite");
        marker.hidden = true;
        let selectedTime = null;
        let start = 0;
        let span = 1;
        const position = time => (time - start) / span;
        const showPoint = (point) => {
            selectedTime = point?.time ?? null;
            marker.hidden = selectedTime === null;
            if (marker.hidden)
                return;
            const x = position(selectedTime);
            marker.style.left = `${x * 100}%`;
            tip.style.transform = `translateX(-${x * 100}%)`;
            tip.textContent = [dateTime.format(selectedTime * 1000), ...keys.map((key, i) => `${heading[i]} · ${format(point[key])}`)].join("\n");
        };
        const inspect = (event) => {
            if (history === null)
                return;
            const rect = svg.getBoundingClientRect();
            const time = start + ((event.clientX - rect.left) / rect.width * span);
            const bucket = Math.round(time / history.step) * history.step;
            const last = history.points.at(-1);
            const nearEnd = Math.abs(event.clientX - rect.right) < 5;
            showPoint(nearEnd ? last : history.points.find(point => point.time === bucket));
        };
        plot.addEventListener("pointermove", (event) => inspect(event));
        plot.addEventListener("click", (event) => inspect(event));
        plot.addEventListener("pointerleave", (event) => {
            if (event.pointerType !== "touch")
                showPoint(null);
        });
        plot.addEventListener("focus", (_event) => showPoint(history?.points.at(-1)));
        plot.addEventListener("blur", (_event) => showPoint(null));
        plot.addEventListener("keydown", (event) => {
            if ((history === null) || !["ArrowLeft", "ArrowRight", "Escape"].includes(event.key))
                return;
            event.preventDefault();
            const points = history.points;
            const index = points.findIndex(point => point.time === selectedTime);
            const next = index + ((event.key === "ArrowLeft") ? -1 : 1);
            showPoint((event.key === "Escape") ? null : points[Math.max(0, Math.min(next, points.length - 1))]);
        });

        return () => {
            for (const [i, key] of keys.entries()) {
                let value = format(current?.[key]);
                if (key === "active")
                    value += ` / ${count(current?.torrents)}`;
                if (key === "ram_used")
                    value += ` / ${size(current?.ram_total)}`;
                labels[i].textContent = value;
            }
            const points = history?.points ?? [];
            const step = history?.step ?? 5;
            span = range.duration - step;
            start = (points.at(-1)?.time ?? 0) - span;
            const peak = Math.max(2, ...keys.map(key => current?.[key] ?? 0), ...points.flatMap(point => keys.map(key => point[key] ?? 0)));
            const max = maximum ?? (Math.ceil(peak / 2) * 2);
            for (const [i, tick] of ticks.entries())
                tick.textContent = format(max * (1 - i / 2)) + unit;

            const hasData = points.some(point => keys.some(key => Number.isFinite(point[key])));
            empty.textContent = hasData ? "" : ((history === null) ? "—" : label("No samples", "Нет замеров"));
            axis.replaceChildren();
            if (points.length > 0) {
                const clock = new Intl.DateTimeFormat(locale, (range.key === "31d") ? { month: "short", day: "numeric" } : { hour: "2-digit", minute: "2-digit" });
                for (const fraction of [0, 0.5, 1])
                    element(axis, "span", clock.format((start + span * fraction) * 1000));
            }
            for (const [i, key] of keys.entries()) {
                let path = "";
                let previous = null;
                for (const point of points) {
                    if (!Number.isFinite(point[key]))
                        continue;
                    const x = (position(point.time) * 1000).toFixed(2);
                    const y = (100 - point[key] / max * 100).toFixed(2);
                    // A zero length round stroke also makes an isolated sample visible.
                    path += (point.time - previous === step) ? `L${x} ${y}` : `M${x} ${y}h0`;
                    previous = point.time;
                }
                paths[i].setAttribute("d", path);
            }
            showPoint(points.find(point => point.time === selectedTime));
        };
    };
    const charts = [
        chart([label("Download", "Загрузка"), label("Upload", "Отдача")], ["download", "upload"], speed),
        chart(["CPU"], ["cpu"], percent, 100),
        chart([label("RAM used / total", "ОЗУ занято / всего")], ["ram_used"], size),
        chart([label("Fullest volume", "Самый заполненный том")], ["disk_percent"], percent, 100),
        chart([label("Active / total torrents", "Активные торренты / всего")], ["active"], count, null, label(" torrents", " шт."))
    ];
    const renderCharts = () => {
        for (const render of charts)
            render();
    };

    const tables = element(panel, "div", "", "monitorTables");
    const table = (heading, columns) => {
        const section = element(tables, "section");
        element(section, "h3", heading);
        const node = element(section, "table");
        const row = node.createTHead().insertRow();
        for (const column of columns)
            element(row, "th", column).scope = "col";
        return node.createTBody();
    };
    const disks = table(label("Storage", "Хранилище"), [label("Mount", "Путь"), label("Used", "Занято"), label("Total", "Всего"), label("Available", "Доступно")]);
    const traffic = table(label("Traffic", "Трафик"), [label("Period", "Период"), label("Source", "Источник"), label("Received", "Входящий"), label("Sent", "Исходящий")]);
    element(traffic.closest("section"), "p", label("Server totals include qBittorrent. Only monitored intervals count. Periods follow server time.", "Трафик сервера включает qBittorrent. Учтены только периоды работы мониторинга. Даты по времени сервера."));
    const renderTables = () => {
        disks.replaceChildren();
        for (const disk of current?.disks ?? []) {
            const row = disks.insertRow();
            element(row, "th", disk.path).scope = "row";
            for (const key of ["used", "total", "available"])
                row.insertCell().textContent = size(disk[key]);
        }
        if (disks.childElementCount === 0)
            disks.insertRow().insertCell().textContent = "—";
        traffic.replaceChildren();
        for (const [period, text] of [
                ["day", label("Today", "Сегодня")],
                ["month", label("Month to date", "С начала месяца")]
            ]) {
            for (const source of ["host", "client"]) {
                const row = traffic.insertRow();
                const data = current?.traffic?.[period]?.[source];
                if (source === "host")
                    element(row, "th", text).rowSpan = 2;
                row.insertCell().textContent = (source === "host") ? label("Server", "Сервер") : "qBittorrent";
                row.insertCell().textContent = size(data?.rx);
                row.insertCell().textContent = size(data?.tx);
            }
        }
    };

    let timer;
    let request = null;
    let refreshHistory = true;
    let lastHistoryTime = 0;
    const visible = () => !document.hidden && !panel.classList.contains("invisible");
    const get = async (endpoint, signal) => {
        const response = await fetch(`api/v2/monitoring/${endpoint}`, {
            cache: "no-store",
            signal: AbortSignal.any([signal, AbortSignal.timeout(12000)])
        });
        if (!response.ok)
            throw response;
        return response.json();
    };
    const poll = async () => {
        const controller = new AbortController();
        request = controller;
        const signal = controller.signal;
        const started = Date.now();
        let retry = true;
        try {
            const info = await get("info", signal);
            signal.throwIfAborted();
            current = info;
            renderTables();
            timestamp.textContent = Number.isFinite(info.time) ? dateTime.format(info.time * 1000) : "—";

            // Keep server averages for minute/hour buckets. Reload after a missed sample.
            const last = history?.points.at(-1)?.time;
            const step = history?.step ?? 5;
            const bucket = Number.isFinite(info.time) ? Math.floor(info.time / step) * step : Number.NaN;
            const hourly = range.key === "1h";
            const missed = (last !== undefined) && (hourly
                ? (bucket > last + step)
                : ((bucket >= last + history.step) || (bucket - lastHistoryTime >= 60)));
            if (refreshHistory || (last === undefined) || missed || (bucket < last)) {
                const data = await get(`history?range=${range.key}`, signal);
                signal.throwIfAborted();
                if (!Array.isArray(data.points) || !(data.step > 0))
                    throw new Error("Invalid monitoring history");
                history = data;
                lastHistoryTime = bucket;
                refreshHistory = false;
            }
            else if (hourly && Number.isFinite(bucket)) {
                history.points = history.points.filter(point => (point.time > bucket - range.duration) && (point.time !== bucket));
                history.points.push({ ...info, time: bucket });
            }
            status.textContent = "";
        }
        catch (error) {
            if (signal.aborted)
                return;
            if ([401, 403].includes(error.status)) {
                status.textContent = label("Session expired. Reload to sign in.", "Сессия истекла. Обновите страницу для входа.");
                retry = false;
            }
            else if ([404, 405, 501].includes(error.status)) {
                status.textContent = label("Monitoring is unavailable on this server.", "Сервер не поддерживает мониторинг.");
                retry = false;
            }
            else {
                status.textContent = label("Update failed. Retrying…", "Не удалось обновить данные. Повторяем запрос…");
                refreshHistory = true;
            }
        }
        finally {
            request = null;
            if (visible()) {
                if (signal.aborted) {
                    void poll();
                }
                else {
                    renderCharts();
                    if (retry)
                        timer = setTimeout(poll, Math.max(1000, 5000 - (Date.now() - started)));
                }
            }
        }
    };
    const restart = () => {
        clearTimeout(timer);
        refreshHistory = true;
        if (request !== null)
            request.abort();
        else if (visible())
            void poll();
    };
    document.addEventListener("panelsettingschanged", (_event) => restart());
    document.addEventListener("visibilitychange", (_event) => restart());
    const setActive = (active) => {
        panel.classList.toggle("invisible", !active);
        if (active && (current === null)) {
            status.textContent = label("Loading…", "Загрузка…");
            renderCharts();
            renderTables();
        }
        restart();
    };
    return Object.freeze({ setActive });
})();
