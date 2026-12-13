/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Sites = (() => {
    const { add, button, text, request, poller } = window.qBittorrent.Panel;
    const panel = document.getElementById("sitesPanel");
    const title = text("Sites", "Сайты");
    document.getElementById("sitesTabButton").textContent = title;
    const header = add(panel, "header");
    add(header, "h2", title);
    const create = button(header, text("Add site", "Добавить сайт"), () => edit(), "primary");
    create.disabled = true;
    const programs = add(panel, "div", "", "sitePrograms");
    const root = add(panel, "p");
    const status = add(panel, "p");
    status.setAttribute("role", "status");
    const feedback = add(panel, "p", "", "panelError");
    feedback.setAttribute("role", "alert");
    const list = add(panel, "div", "", "siteList");
    const dialog = add(document.body, "dialog", "", "panelDialog");
    const form = add(dialog, "form");
    const engines = { nginx: "nginx", apache: "Apache", caddy: "Caddy" };
    const types = { static: text("Static files", "Статические файлы"), proxy: text("Reverse proxy", "Обратный прокси") };
    let info = null;
    let snapshot = "";
    let saving = false;

    const lock = () => {
        const disabled = saving || (info === null) || info.busy;
        create.disabled = disabled || !Object.values(info.engines).some(Boolean);
        list.inert = disabled;
        for (const action of list.querySelectorAll("button"))
            action.disabled = disabled;
    };
    const change = async (command, data) => {
        if (saving || info.busy)
            return;
        saving = true;
        lock();
        feedback.textContent = "";
        const error = form.querySelector(".panelError");
        if (dialog.open)
            error.textContent = "";
        form.inert = true;
        try {
            const result = await request(`sites/${command}`, data);
            if (result.ok !== true)
                throw new Error(result.error || text("Operation failed", "Ошибка операции"));
            dialog.close();
            info = null;
            status.textContent = text("Updating…", "Обновление…");
        }
        catch (reason) {
            (dialog.open ? error : feedback).textContent = reason.message;
        }
        finally {
            form.inert = false;
            saving = false;
            lock();
            if (!panel.classList.contains("invisible"))
                setActive(true);
        }
    };
    const field = (label, key, value, options = null) => {
        const line = add(form, "label");
        add(line, "span", label);
        const input = add(line, options === null ? "input" : "select");
        if (options !== null) {
            for (const [id, name] of Object.entries(options)) {
                const option = add(input, "option", name);
                option.value = id;
                if ((key === "engine") && !info.engines[id])
                    option.disabled = true;
            }
        }
        input.required = true;
        input.name = key;
        input.value = value;
        return input;
    };
    const open = (label, command, validate = () => true) => {
        dialog.setAttribute("aria-label", form.querySelector("h2").textContent);
        const error = add(form, "p", "", "panelError");
        error.setAttribute("role", "alert");
        const actions = add(form, "footer");
        button(actions, text("Cancel", "Отмена"), () => dialog.close());
        add(actions, "button", label, "primary").type = "submit";
        const controller = new AbortController();
        form.addEventListener("submit", (event) => {
            event.preventDefault();
            error.textContent = "";
            if (info?.busy !== false) {
                error.textContent = text("Wait for the current operation to finish.", "Дождитесь завершения операции.");
                return;
            }
            const data = Object.fromEntries(new FormData(form));
            const problem = validate(data);
            if (problem !== true) {
                error.textContent = problem;
                return;
            }
            void change(command, data);
        }, { signal: controller.signal });
        dialog.addEventListener("close", (_event) => controller.abort(), { once: true });
        dialog.showModal();
    };
    const validProxy = (target) => {
        const match = /^http:\/\/127\.0\.0\.1:([1-9]\d{0,4})$/u.exec(target);
        return (match !== null) && (Number(match[1]) <= 65535);
    };
    const edit = (site = null) => {
        form.replaceChildren();
        add(form, "h2", site === null ? text("New site", "Новый сайт") : text("Edit site", "Изменить сайт"));
        const domain = field(text("Domain", "Домен"), "domain", site?.domain ?? "");
        domain.placeholder = "example.org";
        domain.readOnly = site !== null;
        domain.pattern = "[a-zA-Z0-9.\\-]+";
        domain.maxLength = 253;
        const engine = field(text("Web server", "Веб-сервер"), "engine", site?.engine ?? Object.keys(engines).find(key => info.engines[key]), engines);
        const type = field(text("Type", "Тип"), "type", site?.type ?? "static", types);
        const target = field("", "target", site?.target ?? "");
        const help = add(form, "p");
        const updateTarget = () => {
            const files = type.value === "static";
            target.maxLength = files ? 101 : 22;
            target.previousElementSibling.textContent = files ? text("Folder", "Папка") : text("Destination", "Адрес");
            target.placeholder = files ? "landing" : "http://127.0.0.1:3000";
            help.textContent = files
                ? text(`Folder inside ${info.root}. A new folder gets an index.html on first start.`, `Папка внутри ${info.root}. При первом запуске в новой папке появится index.html.`)
                : text("Use HTTP on 127.0.0.1 with a port.", "Укажите HTTP-адрес на 127.0.0.1 с портом.");
        };
        updateTarget();
        type.addEventListener("change", (_event) => updateTarget());
        const ports = ["http", "https"].map((key) => {
            const input = field(key.toUpperCase(), key, "");
            input.type = "number";
            input.min = 1;
            input.max = 65535;
            return input;
        });
        const updatePorts = () => {
            const other = info.sites.find(item => (item.source !== "system") && item.enabled && (item.engine === engine.value) && (item.domain !== site?.domain));
            for (const port of ports) {
                port.readOnly = other !== undefined;
                port.value = other?.[port.name] ?? site?.[port.name] ?? ((port.name === "http") ? 80 : 443);
            }
        };
        updatePorts();
        engine.addEventListener("change", (_event) => updatePorts());
        add(form, "p", text("Sites on the same web server share ports. New sites start stopped.", "У одного веб-сервера общие порты для всех сайтов. Новый сайт нужно запустить вручную."));
        open(text("Save", "Сохранить"), "save", (data) => {
            data.domain = data.domain.toLowerCase();
            data.target = data.target.trim();
            if ((site === null) && info.sites.some(item => item.domain === data.domain))
                return text("Domain already exists.", "Такой домен уже есть.");
            if ((data.type === "static") && (/[\\/]/u.test(data.target) || [".", "..", ""].includes(data.target)))
                return text("Enter one folder name without slashes.", "Введите имя папки без слешей.");
            if ((data.type === "proxy") && !validProxy(data.target))
                return text("Use http://127.0.0.1 with a port.", "Укажите адрес вида http://127.0.0.1:3000.");
            const pair = [Number(data.http), Number(data.https)];
            if ((pair[0] === pair[1]) || info.sites.some(item => (item.source !== "system") && item.enabled && (item.domain !== data.domain) && (item.engine !== data.engine) && (pair.includes(item.http) || pair.includes(item.https))))
                return text("Choose different ports for each server.", "Выберите разные порты для каждого веб-сервера.");
            return true;
        });
    };
    const certificate = (site) => {
        form.replaceChildren();
        add(form, "h2", `Let's Encrypt · ${site.domain}`);
        field(text("Domain", "Домен"), "domain", site.domain).readOnly = true;
        add(form, "p", text("DNS must point to this server and port 80 must be reachable from the internet.", "DNS домена должен указывать на этот сервер. Порт 80 должен быть доступен из интернета."));
        field("Email", "email", "").type = "email";
        const terms = add(form, "a", text("Let's Encrypt subscriber agreement", "Условия Let's Encrypt"));
        terms.href = "https://letsencrypt.org/repository/";
        terms.target = "_blank";
        terms.rel = "noopener noreferrer";
        const agree = field(text("I accept the terms", "Принимаю условия"), "agree", "true");
        agree.type = "checkbox";
        agree.value = "true";
        agree.checked = false;
        open(text("Issue certificate", "Выпустить сертификат"), "certificate");
    };
    const systemAction = (site, command, label) => {
        const { source, domain, engine, revision } = site;
        const editing = command === "save";
        form.replaceChildren();
        add(form, "h2", label);
        add(form, "p", text(`System configuration · ${engines[engine]}`, `Системная конфигурация · ${engines[engine]}`));
        if (editing) {
            const files = site.type === "static";
            const target = field(files ? text("Absolute path", "Полный путь") : text("Destination", "Адрес"), "target", site.target);
            target.placeholder = files ? "/var/www/example" : "http://127.0.0.1:3000";
        }
        add(form, "p", text("The change applies to all listed domains.", "Изменение затронет все перечисленные домены."));
        const domains = add(form, "ul", "", "systemDomains");
        for (const name of [domain, ...site.aliases])
            add(domains, "li", name);
        open(editing ? text("Save", "Сохранить") : label, command, (data) => {
            const current = info.sites.find(item => (item.source === "system") && (item.engine === engine) && (item.domain === domain));
            if (!current || (current.revision !== revision) || (current.enabled !== site.enabled) || !(editing ? current.canEdit : current.canToggle))
                return text("Configuration changed. Reopen this site.", "Конфигурация изменилась. Откройте сайт заново.");
            if (editing) {
                data.target = data.target.trim();
                if ((site.type === "static") && !data.target.startsWith("/"))
                    return text("Enter an absolute path.", "Укажите полный путь к каталогу.");
                if ((site.type === "proxy") && !validProxy(data.target))
                    return text("Use HTTP on 127.0.0.1 with a port.", "Укажите HTTP-адрес на 127.0.0.1 с портом.");
            }
            Object.assign(data, { source, domain, engine, revision });
            return true;
        });
    };
    const renderSystem = (site, row, heading) => {
        add(heading, "strong", site.enabled ? text("Enabled", "Включён") : text("Disabled", "Отключён"), site.enabled ? "siteRunning" : "");
        const type = types[site.type] ?? text("Custom configuration", "Своя конфигурация");
        add(row, "p", [text("System", "Системный"), engines[site.engine], type, site.target].filter(Boolean).join(" · "));
        if (site.aliases.length)
            add(row, "p", `${text("Aliases", "Алиасы")} · ${site.aliases.join(", ")}`);
        if (!site.canToggle && !site.canEdit) {
            add(row, "p", text("Read only", "Только просмотр"));
            return;
        }
        const actions = add(row, "footer");
        if (site.canToggle) {
            const label = site.enabled ? text("Disable", "Отключить") : text("Enable", "Включить");
            button(actions, label, () => systemAction(site, site.enabled ? "stop" : "start", label));
        }
        if (site.canEdit) {
            const label = text("Edit target", "Изменить назначение");
            button(actions, label, () => systemAction(site, "save", label));
        }
    };
    const renderSite = (site) => {
        const row = add(list, "section");
        const heading = add(row, "header");
        add(heading, "h3", site.domain);
        if (site.source === "system") {
            renderSystem(site, row, heading);
            return;
        }
        const state = site.running ? text("Running", "Работает") : (site.enabled ? text("Not running", "Не запустился") : text("Stopped", "Остановлен"));
        add(heading, "strong", state, site.running ? "siteRunning" : "");
        const target = (site.type === "static") ? `${info.root}/${site.target}` : site.target;
        add(row, "p", `${engines[site.engine]} · ${types[site.type]} · ${target}`);
        const tls = (site.engine === "caddy") ? text("Automatic HTTPS", "Автоматический HTTPS") : (site.tls ? text("TLS enabled", "TLS включён") : text("No certificate", "Нет сертификата"));
        add(row, "p", `HTTP ${site.http} · HTTPS ${site.https} · ${tls}`);
        if (site.error)
            add(row, "p", site.error, "panelError");
        const actions = add(row, "footer");
        const domain = site.domain;
        if (site.enabled || site.running) {
            button(actions, text("Stop", "Остановить"), () => change("stop", { domain }));
            if (site.running && (site.engine !== "caddy") && (site.http === 80) && info.certbot)
                button(actions, text("Certificate", "Сертификат"), () => certificate(site));
            add(row, "p", text("Stop before editing or removing.", "Для изменения или удаления остановите сайт."));
        }
        else {
            if (info.engines[site.engine])
                button(actions, text("Start", "Запустить"), () => change("start", { domain }));
            button(actions, text("Edit", "Изменить"), () => edit(site));
            button(actions, text("Remove", "Удалить"), () => {
                if (confirm(text(`Remove ${domain}? Files will be kept.`, `Удалить сайт ${domain}? Файлы останутся на сервере.`)))
                    void change("remove", { domain });
            }, "danger");
        }
    };
    const render = (data) => {
        status.textContent = data.busy ? text("Operation in progress…", "Выполняется операция…") : "";
        const next = JSON.stringify(data);
        if (snapshot === next)
            return;
        snapshot = next;
        programs.replaceChildren();
        for (const [key, name] of Object.entries({ ...engines, certbot: "Certbot" })) {
            const available = (key === "certbot") ? data.certbot : data.engines[key];
            add(programs, "span", `${name} · ${available ? text("available", "доступен") : text("not installed", "не установлен")}`);
        }
        root.textContent = text(`Static root · ${data.root}`, `Каталог сайтов · ${data.root}`);
        list.replaceChildren();
        if (data.error)
            add(list, "p", data.error, "panelError");
        if (data.systemError)
            add(list, "p", data.systemError, "panelError");
        for (const site of data.sites)
            renderSite(site);
        if (!data.systemError && !data.error && (data.sites.length === 0))
            add(list, "p", text("No sites configured.", "Сайты ещё не добавлены."));
    };
    const setActive = poller(panel, async signal => {
        if (saving)
            return 1000;
        try {
            const data = await request("sites/info", null, signal);
            if (!saving && !signal.aborted) {
                info = data;
                render(data);
            }
        }
        catch (error) {
            if (!signal.aborted) {
                info = null;
                status.textContent = error.message;
            }
        }
        lock();
        return info?.busy ? 1200 : 10000;
    });
    return Object.freeze({ setActive });
})();
