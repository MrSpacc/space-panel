/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, beforeEach, expect, test, vi } from "vitest";

const info = {
    requests: 45,
    firewall: "off",
    auto_block: true,
    sources: [{ name: "webui", state: "ok", parsed: 45, invalid: 0 }],
    ips: [
        { ip: "192.0.2.1", trusted: false, blocked: false },
        { ip: "192.0.2.2", trusted: true, blocked: false }
    ],
    blocks: [{ ip: "192.0.2.3", kind: "manual_block", until: 1797096100 }],
    recent: [{ time: 1797096100, ip: "192.0.2.1", path: "<b>unsafe</b>", source: "webui", status: 403 }]
};
const response = data => ({ ok: true, json: () => Promise.resolve(data) });
let security;
let fetchMock;
const start = async () => {
    security.setActive(true);
    await vi.advanceTimersByTimeAsync(0);
};

beforeEach(async () => {
    vi.useFakeTimers();
    vi.resetModules();
    document.body.innerHTML = '<button id="securityTabButton"></button><section id="securityPanel" class="invisible"></section>';
    window.qBittorrent = { Misc: { friendlyUnit: String }, Panel: { request: vi.fn().mockResolvedValue({ ban_seconds: 180 }) } };
    fetchMock = vi.fn().mockResolvedValue(response(info));
    vi.stubGlobal("fetch", fetchMock);
    await import("../../private/scripts/security.js");
    security = window.qBittorrent.Security;
});

afterEach(() => {
    security?.setActive(false);
    document.body.replaceChildren();
    vi.restoreAllMocks();
    vi.unstubAllGlobals();
    vi.useRealTimers();
});

test("Display log values as text, show scope and filter by IPv6 substring", async () => {
    await start();
    expect(document.body.textContent).toContain("WebUI only");
    expect(document.querySelector(".securityPath").textContent).toBe("<b>unsafe</b>");
    expect(document.querySelector(".securityPath b")).toBeNull();
    expect(document.querySelectorAll("button[data-action=block]")).toHaveLength(1);
    const search = document.querySelector(".securityHeader input");
    search.value = "2001:db8";
    search.dispatchEvent(new Event("input"));
    await vi.advanceTimersByTimeAsync(300);
    expect(fetchMock.mock.lastCall[0]).toBe("api/v2/security/info?q=2001%3Adb8");
    expect(document.querySelector("button[data-action=unblock]").dataset.ip).toBe("192.0.2.3");
});

test("Confirm before blocking, show server refusal and refresh after unblocking", async () => {
    const confirm = vi.fn().mockReturnValueOnce(false).mockReturnValueOnce(true);
    vi.stubGlobal("confirm", confirm);
    await start();
    const block = document.querySelector("button[data-action=block]");
    block.click();
    await vi.advanceTimersByTimeAsync(0);
    expect(confirm).toHaveBeenCalledWith(expect.stringContaining("192.0.2.1 for 3 min"));
    expect(fetchMock).toHaveBeenCalledTimes(1);
    fetchMock.mockResolvedValueOnce({ ok: false, status: 403, text: () => Promise.resolve("Protected IP address") });
    block.click();
    await vi.advanceTimersByTimeAsync(0);
    const [url, options] = fetchMock.mock.calls[1];
    expect(url).toBe("api/v2/security/block");
    expect(options.method).toBe("POST");
    expect(options.body.get("ip")).toBe("192.0.2.1");
    expect(document.querySelector(".securityError").textContent).toContain("403 Protected IP address");
    fetchMock.mockResolvedValueOnce(response({ ok: true }));
    document.querySelector("button[data-action=unblock]").click();
    await vi.advanceTimersByTimeAsync(0);
    expect(fetchMock.mock.calls.at(-2)[0]).toBe("api/v2/security/unblock");
    expect(fetchMock.mock.lastCall[0]).toBe("api/v2/security/info");
});

test("Do not overlap polls or poll in the background", async () => {
    const pending = Promise.withResolvers();
    fetchMock.mockReturnValueOnce(pending.promise);
    await start();
    await vi.advanceTimersByTimeAsync(9000);
    expect(fetchMock).toHaveBeenCalledTimes(1);
    pending.resolve(response(info));
    await vi.advanceTimersByTimeAsync(1000);
    expect(fetchMock).toHaveBeenCalledTimes(2);
    await vi.advanceTimersByTimeAsync(3000);
    expect(fetchMock).toHaveBeenCalledTimes(3);
    const hidden = vi.spyOn(document, "hidden", "get").mockReturnValue(true);
    document.dispatchEvent(new Event("visibilitychange"));
    await vi.advanceTimersByTimeAsync(6000);
    expect(fetchMock).toHaveBeenCalledTimes(3);
    hidden.mockRestore();
    document.dispatchEvent(new Event("visibilitychange"));
    await vi.advanceTimersByTimeAsync(0);
    expect(fetchMock).toHaveBeenCalledTimes(4);
    security.setActive(false);
    await vi.advanceTimersByTimeAsync(6000);
    expect(fetchMock).toHaveBeenCalledTimes(4);
});

test("Finish a cancelled read before sending a confirmed block and refresh the report", async () => {
    vi.stubGlobal("confirm", () => true);
    await start();
    const pending = Promise.withResolvers();
    fetchMock.mockReturnValueOnce(pending.promise);
    await vi.advanceTimersByTimeAsync(3000);
    document.querySelector("button[data-action=block]").click();
    expect(fetchMock.mock.lastCall[1].signal.aborted).toBe(true);
    expect(fetchMock).toHaveBeenCalledTimes(2);
    fetchMock.mockResolvedValueOnce(response({ ok: true }));
    pending.resolve(response(info));
    await vi.advanceTimersByTimeAsync(1);
    expect(fetchMock.mock.calls[2][0]).toBe("api/v2/security/block");
    expect(fetchMock.mock.lastCall[0]).toBe("api/v2/security/info");
    expect(document.getElementById("securityFeedback").textContent).toContain("Blocked");
});
