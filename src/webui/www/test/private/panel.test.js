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
