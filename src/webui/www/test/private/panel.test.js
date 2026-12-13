/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, beforeEach, expect, test, vi } from "vitest";

const sample = { domain: "example.org", engine: "nginx", type: "static", target: "landing", http: 80, https: 443, running: false, enabled: false };
const report = { engines: { nginx: true, apache: true, caddy: false }, root: "/srv/www", busy: false, certbot: true, sites: [sample] };
const settings = { auto_block: false, auto_locked: true, sample_seconds: 10, disk_seconds: 30, ban_seconds: 180, flood_limit: 120, login_limit: 12, ssh_limit: 6, scan_limit: 25, forbidden_limit: 50 };
let fetchMock;
const result = data => ({ ok: true, json: () => Promise.resolve(data) });
const tick = () => vi.advanceTimersByTimeAsync(0);
const click = selector => document.querySelector(selector).click();

beforeEach(async () => {
    vi.useFakeTimers();
    vi.resetModules();
    vi.spyOn(document.documentElement, "lang", "get").mockReturnValue("ru-RU");
    document.body.innerHTML = `
        <button id="panelSettingsButton"></button>
        <menu id="mainWindowTabsList">
            <button id="homeTabButton" data-view="home"></button>
            <button id="transfersTabButton" data-view="transfers">Transfers</button>
            <button id="logoutButton">Logout</button>
            <button id="sitesTabButton" data-view="sites"></button>
        </menu>
        <section class="invisible" id="homePanel"></section>
        <section class="invisible" id="sitesPanel"></section>`;
    window.qBittorrent = {
        ClientData: { get: vi.fn(), set: vi.fn() },
        ColorScheme: { update: vi.fn() },
        Misc: { friendlyUnit: String }
    };
    fetchMock = vi.fn((url) => {
        if (url.endsWith("/info"))
            return Promise.resolve(result(report));
        if (url.startsWith("api/v2/panel/"))
            return Promise.resolve(result(settings));
        return Promise.resolve(result({ ok: true }));
    });
    vi.stubGlobal("fetch", fetchMock);
    await import("../../private/scripts/panel.js");
    await import("../../private/scripts/sites.js");
    await import("../../private/scripts/panel-settings.js");
});

afterEach(() => {
    window.qBittorrent.Sites.setActive(false);
    window.qBittorrent.Panel.setActive(false);
    vi.unstubAllGlobals();
    vi.restoreAllMocks();
    vi.useRealTimers();
    document.body.replaceChildren();
});

test("Russian navigation works when the translation catalog leaves English labels", () => {
    expect(document.getElementById("transfersTabButton").textContent).toBe("Торренты");
    expect(document.getElementById("logoutButton").textContent).toBe("Выйти");
});

test("Home shows individual failures without hiding available site data", async () => {
    fetchMock.mockRejectedValueOnce(new Error("offline"));
    window.qBittorrent.Panel.setActive(true);
    await tick();
    const text = document.getElementById("homePanel").textContent;
    expect(text).toContain("offline");
    expect(text).toContain("example.org");
    expect(fetchMock.mock.calls.map(call => call[0])).toEqual(["api/v2/monitoring/info", "api/v2/sites/info", "api/v2/security/info"]);
});

test("Home reports host traffic for each period and preserves missing values", async () => {
    fetchMock.mockResolvedValueOnce(result({
        traffic: {
            day: { host: { rx: 0, tx: 15 }, client: { rx: 8, tx: 9 } },
            month: { host: { rx: 120, tx: null } }
        }
    }));
    window.qBittorrent.Panel.setActive(true);
    await tick();
    const values = Array.from(document.querySelectorAll(".trafficPeriod strong"), node => node.textContent);
    expect(values).toEqual(["0", "15", "120", "—"]);
});

test("Reopening the site form submits one request with the current values", async () => {
    window.qBittorrent.Sites.setActive(true);
    await tick();
    click("#sitesPanel header button");
    click("dialog[open] footer button");
    await tick();
    click("#sitesPanel header button");
    document.querySelector("dialog[open] [name=domain]").value = "docs.example.org";
    document.querySelector("dialog[open] [name=target]").value = "docs";
    click("dialog[open] .primary");
    await tick();
    const saves = fetchMock.mock.calls.filter(call => call[0] === "api/v2/sites/save");
    expect(saves).toHaveLength(1);
    expect(saves[0][1].body.get("domain")).toBe("docs.example.org");
});

test("Only remove stopped sites after confirmation", async () => {
    window.qBittorrent.Sites.setActive(true);
    await tick();
    const confirm = vi.fn().mockReturnValueOnce(false).mockReturnValueOnce(true);
    vi.stubGlobal("confirm", confirm);
    click(".siteList .danger");
    expect(fetchMock).toHaveBeenCalledTimes(1);
    click(".siteList .danger");
    await tick();
    expect(fetchMock.mock.calls[1][0]).toBe("api/v2/sites/remove");
    expect(fetchMock.mock.calls[1][1].body.get("domain")).toBe("example.org");
});

test("Poll asynchronous start until completion and require certificate agreement", async () => {
    window.qBittorrent.Sites.setActive(true);
    await tick();
    const active = { ...report, sites: [{ ...sample, running: true, enabled: true }] };
    fetchMock.mockResolvedValueOnce(result({ ok: true })).mockResolvedValueOnce(result({ ...report, busy: true })).mockResolvedValueOnce(result(active));
    click(".siteList button");
    await tick();
    expect(fetchMock.mock.calls[1][0]).toBe("api/v2/sites/start");
    expect(document.querySelector("#sitesPanel header button").disabled).toBe(true);
    await vi.advanceTimersByTimeAsync(1200);
    expect(document.querySelector(".siteList .danger")).toBeNull();
    click(".siteList footer button:last-child");
    const consent = document.querySelector("input[name=agree]");
    expect(consent.required).toBe(true);
    expect(consent.checked).toBe(false);
    document.querySelector("input[name=email]").value = "admin@example.org";
    click("dialog[open] .primary");
    expect(fetchMock).toHaveBeenCalledTimes(4);
    consent.checked = true;
    click("dialog[open] .primary");
    await tick();
    expect(fetchMock.mock.calls[4][0]).toBe("api/v2/sites/certificate");
    expect(fetchMock.mock.calls[4][1].body.get("agree")).toBe("true");
});

test("Respect auto lock and send only changed settings", async () => {
    click("#panelSettingsButton");
    click("[data-group=security]");
    await tick();
    expect(document.querySelector("[name=auto_block]").disabled).toBe(true);
    document.querySelector("[name=ban_seconds]").value = "300";
    click("#panelSettings .primary");
    await tick();
    expect(fetchMock.mock.lastCall[0]).toBe("api/v2/panel/configure");
    expect(fetchMock.mock.lastCall[1].body.toString()).toBe("ban_seconds=300");
});

test("Save design and theme in WebUI client data", async () => {
    click("#panelSettingsButton");
    click("[data-group=appearance]");
    document.querySelector("[name=panel_design]").value = "forest";
    document.querySelector("[name=color_scheme]").value = "dark";
    click("#panelSettings .primary");
    await tick();
    expect(window.qBittorrent.ClientData.set).toHaveBeenCalledWith({ panel_design: "forest", color_scheme: "dark" });
    expect(window.qBittorrent.ColorScheme.update).toHaveBeenCalledOnce();
});

test("Black preserves the saved scheme and re-enables it for other designs", async () => {
    const client = window.qBittorrent.ClientData;
    client.get.mockImplementation(key => (key === "color_scheme") ? "light" : "classic");
    click("#panelSettingsButton");
    click("[data-group=appearance]");
    const design = document.querySelector("[name=panel_design]");
    const scheme = document.querySelector("[name=color_scheme]");
    design.value = "black";
    design.dispatchEvent(new Event("change"));
    expect(scheme.disabled).toBe(true);
    click("#panelSettings .primary");
    await tick();
    expect(client.set).toHaveBeenCalledWith({ panel_design: "black" });
    design.value = "forest";
    design.dispatchEvent(new Event("change"));
    expect(scheme.disabled).toBe(false);
    expect(scheme.value).toBe("light");
});

const systemSite = {
    source: "system", domain: "web.example.org", engine: "caddy", revision: "v1",
    aliases: ["www.example.org", "docs.example.org"], enabled: true, type: "static",
    target: "/var/www/main", canEdit: true, canToggle: true
};

const showSystem = async (changes = {}) => {
    fetchMock.mockResolvedValueOnce(result({ ...report, sites: [{ ...systemSite, ...changes }] }));
    window.qBittorrent.Sites.setActive(true);
    await tick();
};

test.each(["start", "stop", "save"])("System %s confirms aliases and sends the original revision", async (command) => {
    await showSystem({ enabled: command !== "start" });
    click(command === "save" ? ".siteList footer button:last-child" : ".siteList footer button");
    expect(fetchMock).toHaveBeenCalledTimes(1);
    const dialog = document.querySelector("dialog[open]");
    expect([...dialog.querySelectorAll("li")].map(node => node.textContent)).toEqual([systemSite.domain, ...systemSite.aliases]);
    const expected = { source: "system", engine: "caddy", domain: "web.example.org", revision: "v1" };
    if (command === "save") {
        expect(dialog.querySelectorAll("input,select")).toHaveLength(1);
        expected.target = "/var/www/docs";
        dialog.querySelector("[name=target]").value = expected.target;
    }
    click("dialog[open] .primary");
    await tick();
    const [url, options] = fetchMock.mock.calls[1];
    expect(url).toBe(`api/v2/sites/${command}`);
    expect(Object.fromEntries(options.body)).toEqual(expected);
});

test("System polling updates permissions and blocks stale edits without losing input", async () => {
    await showSystem();
    click(".siteList footer button:last-child");
    document.querySelector("dialog[open] input").value = "/var/www/changed";
    const updated = { ...systemSite, canToggle: false, canEdit: false, revision: "v2", type: "custom", target: "" };
    fetchMock.mockResolvedValueOnce(result({ ...report, sites: [updated], systemError: "Partial list" }));
    await vi.advanceTimersByTimeAsync(10000);
    expect(document.querySelector(".siteList button")).toBeNull();
    expect(document.querySelector(".siteList").textContent).toContain("Partial list");
    click("dialog[open] .primary");
    expect(document.querySelector("dialog[open] input").value).toBe("/var/www/changed");
    expect(document.querySelector("dialog[open] .panelError").textContent).not.toBe("");
    expect(fetchMock).toHaveBeenCalledTimes(2);
    window.qBittorrent.Sites.setActive(false);
    await vi.advanceTimersByTimeAsync(20000);
    expect(fetchMock).toHaveBeenCalledTimes(2);
});

test("Only edit a system proxy when toggle permission is absent", async () => {
    await showSystem({ canToggle: false, type: "proxy", target: "http://127.0.0.1:8080" });
    expect(document.querySelectorAll(".siteList button")).toHaveLength(1);
    click(".siteList button");
    const input = document.querySelector("dialog[open] [name=target]");
    input.value = "http://127.0.0.1:65536";
    click("dialog[open] .primary");
    expect(fetchMock).toHaveBeenCalledTimes(1);
    input.value = "http://127.0.0.1:8081";
    click("dialog[open] .primary");
    await tick();
    expect(fetchMock.mock.calls[1][0]).toBe("api/v2/sites/save");
    expect(fetchMock.mock.calls[1][1].body.get("target")).toBe(input.value);
});
