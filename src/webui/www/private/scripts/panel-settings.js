/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
(() => {
    const { add, button, text, request } = window.qBittorrent.Panel;
    const client = window.qBittorrent.ClientData;
    const dialog = add(document.body, "dialog", "", "panelDialog");
    dialog.setAttribute("aria-label", text("Settings", "Настройки"));
    dialog.id = "panelSettings";
    const header = add(dialog, "header");
    add(header, "h2", text("Settings", "Настройки"));
    button(header, text("Close", "Закрыть"), () => dialog.close());
    const nav = add(dialog, "nav");
    const form = add(dialog, "form");
    const content = add(form, "div", "", "settingsBody");
    const feedback = add(form, "p");
    feedback.setAttribute("role", "status");
    const footer = add(form, "footer");
    button(footer, text("All qBittorrent settings", "Все настройки qBittorrent"), () => {
        dialog.close();
        document.getElementById("preferencesLink").click();
    });
    const save = add(footer, "button", text("Save", "Сохранить"), "primary");
    save.type = "submit";
    const groups = new Map([
        ["general", text("General", "Общие")],
        ["appearance", text("Appearance", "Оформление")],
        ["transfers", text("Torrents", "Торренты")],
        ["monitoring", text("Monitoring", "Мониторинг")],
        ["security", text("Security", "Защита")]
    ]);
    const limits = [
        ["flood_limit", text("HTTP requests per 10 s", "HTTP-запросов за 10 с"), 30, 1000],
        ["login_limit", text("Failed web logins per 5 min", "Ошибок входа в WebUI за 5 мин"), 2, 100],
        ["ssh_limit", text("Failed SSH logins per 5 min", "Ошибок входа по SSH за 5 мин"), 2, 100],
        ["scan_limit", text("Scan attempts per minute", "Попыток сканирования за минуту"), 5, 200],
        ["forbidden_limit", text("HTTP 403 per 5 min", "Ошибок HTTP 403 за 5 мин"), 5, 500],
        ["ban_seconds", text("Block duration (s)", "Блокировка, с"), 60, 900]
    ];
    let settings = null;
    let saving = false;
    let active;
    let loading = null;
    const field = (label, key, tag = "input") => {
        const row = add(content, "label");
        add(row, "span", label);
        const control = add(row, tag);
        control.name = key;
        return control;
    };
    const select = (label, key, options, value) => {
        const control = field(label, key, "select");
        for (const [id, title] of options)
            add(control, "option", title).value = id;
        control.value = value;
        return control;
    };
    const number = (key, label, min, max) => {
        const input = field(`${label} (${min}–${max})`, key);
        input.type = "number";
        input.min = min;
        input.max = max;
        input.required = true;
        input.value = settings[key];
    };
    const show = async (group) => {
        loading?.abort();
        active = group;
        for (const tab of nav.children)
            tab.setAttribute("aria-pressed", String(tab.dataset.group === group));
        content.replaceChildren();
        feedback.textContent = "";
        feedback.className = "";
        save.disabled = false;
        if (group === "general") {
            const views = [...document.querySelectorAll("#mainWindowTabsList button")].map(tab => [tab.dataset.view, tab.textContent]);
            select(text("Start page", "Стартовая страница"), "start_view", views, localStorage.getItem("panel_start_view") ?? "home");
            add(content, "p", text("Applies to this browser. Language and advanced options are in all qBittorrent settings.", "Выбор сохраняется в этом браузере. Язык и расширенные параметры доступны во всех настройках qBittorrent."));
            return;
        }
        if (group === "appearance") {
            const design = select(text("Design", "Дизайн"), "panel_design", [
                ["classic", text("Classic", "Классический")],
                ["forest", text("Forest", "Лес")],
                ["ink", text("Ink", "Чернила")],
                ["black", text("Black", "Чёрный")]
            ], client.get("panel_design") ?? "classic");
            const scheme = select(text("Color scheme", "Цветовая схема"), "color_scheme", [
                ["system", text("System", "Системная")], ["light", text("Light", "Светлая")], ["dark", text("Dark", "Тёмная")]
            ], client.get("color_scheme") ?? "system");
            const hint = add(content, "p", text("Black always uses dark mode. Your color scheme is saved for other designs.", "В чёрном оформлении всегда используется тёмная схема. Для других оформлений ваш выбор сохранится."));
            const updateScheme = () => {
                scheme.disabled = design.value === "black";
                hint.hidden = !scheme.disabled;
            };
            design.addEventListener("change", (_event) => updateScheme());
            updateScheme();
            return;
        }
        if (group === "transfers") {
            const input = field(text("Saved folders", "Сохранённые папки"), "saved_locations", "textarea");
            input.rows = 6;
            input.value = window.qBittorrent.SavedLocations.normalize(client.get("saved_locations")).join("\n");
            add(content, "p", text("One server path per line.", "Каждый путь на сервере укажите с новой строки."));
            return;
        }

        loading = new AbortController();
        const signal = loading.signal;
        save.disabled = true;
        feedback.textContent = text("Loading…", "Загрузка…");
        try {
            const data = await request("panel/settings", null, signal);
            signal.throwIfAborted();
            settings = data;
            if (group === "monitoring") {
                select(text("Sample interval", "Интервал замеров"), "sample_seconds", [5, 10, 15, 30, 60].map(value => [value, value + text(" s", " с")]), data.sample_seconds);
                number("disk_seconds", text("Disk refresh (s)", "Обновление дисков, с"), 10, 600);
            }
            else {
                const auto = field(text("Automatic blocking", "Автоматическая блокировка"), "auto_block");
                auto.type = "checkbox";
                auto.checked = data.auto_block;
                auto.disabled = data.auto_locked && !data.auto_block;
                if (data.auto_locked)
                    add(content, "p", text("Enabling automatic blocks is locked on the server.", "Включение автоблокировки запрещено на сервере."));
                for (const limit of limits)
                    number(...limit);
            }
            feedback.textContent = "";
            save.disabled = false;
        }
        catch (error) {
            if (!signal.aborted) {
                feedback.className = "panelError";
                feedback.textContent = error.message;
            }
        }
    };
    for (const [group, label] of groups)
        button(nav, label, () => show(group)).dataset.group = group;

    form.addEventListener("submit", async (event) => {
        event.preventDefault();
        if (save.disabled)
            return;
        const data = Object.fromEntries(new FormData(form));
        saving = true;
        dialog.inert = true;
        save.disabled = true;
        feedback.className = "";
        feedback.textContent = text("Saving…", "Сохранение…");
        try {
            if (active === "general") {
                localStorage.setItem("panel_start_view", data.start_view);
            }
            else if (active === "appearance") {
                const appearance = { panel_design: data.panel_design };
                if (data.panel_design !== "black")
                    appearance.color_scheme = (data.color_scheme === "system") ? null : data.color_scheme;
                await client.set(appearance);
                window.qBittorrent.ColorScheme.update();
            }
            else if (active === "transfers") {
                await client.set({ saved_locations: window.qBittorrent.SavedLocations.normalize(data.saved_locations) });
            }
            else {
                if (active === "security")
                    data.auto_block = form.elements.namedItem("auto_block").checked;
                const changes = Object.fromEntries(Object.entries(data).filter(([key, value]) => String(settings[key]) !== String(value)));
                if (Object.keys(changes).length > 0) {
                    settings = await request("panel/configure", changes);
                    document.dispatchEvent(new CustomEvent("panelsettingschanged", { detail: settings }));
                }
            }
            feedback.textContent = text("Saved", "Сохранено");
        }
        catch (error) {
            feedback.className = "panelError";
            feedback.textContent = error.message;
        }
        finally {
            dialog.inert = false;
            saving = false;
            save.disabled = false;
        }
    });
    dialog.addEventListener("cancel", (event) => {
        if (saving)
            event.preventDefault();
    });
    dialog.addEventListener("close", (_event) => loading?.abort());
    document.getElementById("panelSettingsButton").addEventListener("click", (_event) => {
        dialog.showModal();
        void show("general");
    });
})();
