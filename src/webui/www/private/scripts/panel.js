/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Panel = (() => {
    const ru = document.documentElement.lang.startsWith("ru");
    const text = (en, russian) => ru ? russian : en;
    const add = (parent, tag, value = "", className = "") => {
        const node = document.createElement(tag);
        node.className = className;
        node.textContent = value;
        parent.append(node);
        return node;
    };
    const button = (parent, label, handler, className = "") => {
        const node = add(parent, "button", label, className);
        node.type = "button";
        node.addEventListener("click", (event) => handler(event));
        return node;
    };
    const request = async (endpoint, data = null, signal = null) => {
        const options = { cache: "no-store", signal: AbortSignal.timeout(15000) };
        if (signal !== null)
            options.signal = AbortSignal.any([signal, options.signal]);
        if (data !== null) {
            options.method = "POST";
            options.body = new URLSearchParams(data);
        }
        const response = await fetch(`api/v2/${endpoint}`, options);
        if (!response.ok)
            throw new Error(`HTTP ${response.status} ${(await response.text()).slice(0, 320)}`);
        return response.json();
    };

    // Only schedule the next read after the previous one settles.
    const poller = (panel, update) => {
        let timer;
        let pending = null;
        const visible = () => !document.hidden && !panel.classList.contains("invisible");
        const run = async () => {
            if (!visible() || (pending !== null))
                return;
            pending = new AbortController();
            let delay = 5000;
            try {
                delay = await update(pending.signal);
            }
            finally {
                const cancelled = pending.signal.aborted;
                pending = null;
                if (visible())
                    timer = setTimeout(run, cancelled ? 0 : delay);
            }
        };
        const restart = () => {
            clearTimeout(timer);
            pending?.abort();
            void run();
        };
        document.addEventListener("visibilitychange", (_event) => restart());
        return (active) => {
            panel.classList.toggle("invisible", !active);
            restart();
        };
    };

    const home = document.getElementById("homePanel");
    document.getElementById("homeTabButton").textContent = text("Home", "Главная");
    if (ru) {
        document.getElementById("transfersTabButton").lastChild.textContent = "Торренты";
        document.getElementById("logoutButton").textContent = "Выйти";
    }
    const heading = add(home, "header");
    add(heading, "h2", text("Server overview", "Обзор сервера"));
    const updated = add(heading, "span");
    const overview = add(home, "div", "", "overview");
    const section = (title, view) => {
        const box = add(overview, "section");
        const h = add(box, "h3");
        button(h, title, () => document.getElementById(`${view}TabButton`).click());
        return add(box, "div");
    };
    const server = section(text("Resources", "Ресурсы"), "monitoring");
    const sites = section(text("Sites", "Сайты"), "sites");
    const security = section(text("Security", "Защита"), "security");
    const torrents = section(text("Torrents", "Торренты"), "transfers");
    const amount = (bytes, rate = false) => Number.isFinite(bytes) ? window.qBittorrent.Misc.friendlyUnit(bytes, rate) : "—";
    const percent = value => Number.isFinite(value) ? `${Math.round(value)}%` : "—";
    const stat = (parent, title, value, usage = null) => {
        const item = add(parent, "div", "", "overviewStat");
        add(item, "span", title);
        add(item, "strong", value ?? "—");
        if (Number.isFinite(usage)) {
            const bar = add(item, "progress");
            bar.max = 100;
            bar.value = usage;
            bar.setAttribute("aria-label", title);
        }
    };
    const display = (target, result, render) => {
        target.replaceChildren();
        if (result.status === "fulfilled")
            render(result.value);
        else
            add(target, "p", result.reason.message, "panelError");
    };
    const setActive = poller(home, async signal => {
        const [resources, hosts, guard] = await Promise.allSettled(["monitoring/info", "sites/info", "security/info"].map(endpoint => request(endpoint, null, signal)));
        if (signal.aborted)
            return 0;
        updated.textContent = `${text("Checked", "Проверено")} ${new Date().toLocaleTimeString()}`;
        display(server, resources, (data) => {
            stat(server, "CPU", percent(data.cpu), data.cpu);
            const ram = Number.isFinite(data.ram_used) && (data.ram_total > 0) ? (100 * data.ram_used / data.ram_total) : null;
            stat(server, text("Memory", "Память"), `${amount(data.ram_used)} / ${amount(data.ram_total)}`, ram);
            stat(server, text("Fullest volume", "Самый заполненный том"), percent(data.disk_percent), data.disk_percent);
        });
        display(sites, hosts, (data) => {
            stat(sites, text("Running / total", "Работают / всего"), `${data.sites.filter(site => site.running).length} / ${data.sites.length}`);
            for (const site of data.sites.slice(0, 3))
                stat(sites, site.domain, site.running ? text("Running", "Работает") : text("Stopped", "Остановлен"));
            if (data.error)
                add(sites, "p", data.error, "panelError");
        });
        display(security, guard, (data) => {
            stat(security, text("Incidents", "Инциденты"), data.alerts_count);
            stat(security, text("Blocked IPs", "Заблокировано IP"), data.banned);
            stat(security, text("Failed logins", "Ошибки входа"), data.auth_failures);
        });
        display(torrents, resources, (data) => {
            stat(torrents, text("Active / total", "Активны / всего"), `${data.active ?? "—"} / ${data.torrents ?? "—"}`);
            stat(torrents, text("Download", "Загрузка"), amount(data.download, true));
            stat(torrents, text("Upload", "Отдача"), amount(data.upload, true));
        });
        return 5000;
    });
    return Object.freeze({ add, button, text, request, poller, setActive });
})();
