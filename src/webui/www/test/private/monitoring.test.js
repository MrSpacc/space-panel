/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, beforeEach, expect, test, vi } from "vitest";

let monitoring;
let fetchMock;
const info = { time: 100, download: 0, cpu: null, disks: [{ path: "/data", used: 0 }] };
const history = { step: 5, points: [{ time: 85, download: 0 }, { time: 95, download: 1 }, { time: 100, download: 0 }] };
const respond = data => ({ ok: true, json: () => Promise.resolve(data) });

beforeEach(async () => {
    vi.useFakeTimers();
    vi.resetModules();
    document.body.innerHTML = '<button id="monitoringTabButton"></button><section id="monitoringPanel" class="invisible"></section>';
    window.qBittorrent = { Misc: { friendlyUnit: String } };
    fetchMock = vi.fn(url => Promise.resolve(respond(url.endsWith("info") ? info : history)));
    vi.stubGlobal("fetch", fetchMock);
    await import("../../private/scripts/monitoring.js");
    monitoring = window.qBittorrent.Monitoring;
});

afterEach(() => {
    monitoring?.setActive(false);
    document.body.replaceChildren();
    vi.unstubAllGlobals();
    vi.useRealTimers();
});

test("Distinguish zero and null, keep gaps and replace duplicate buckets and removed mounts", async () => {
    monitoring.setActive(true);
    await vi.advanceTimersByTimeAsync(0);
    const values = document.querySelectorAll(".monitorValues strong");
    expect(values[0].textContent).toBe("0");
    expect(values[2].textContent).toBe("—");
    const path = document.querySelector(".monitorPlot path");
    expect(path.getAttribute("d").match(/[ML]/gu)).toEqual(["M", "M", "L"]);
    expect(document.body.textContent).toContain("/data");
    fetchMock.mockResolvedValueOnce(respond({ ...info, disks: [] }));
    await vi.advanceTimersByTimeAsync(5000);
    expect(document.body.textContent).not.toContain("/data");
    expect(path.getAttribute("d").match(/[ML]/gu)).toEqual(["M", "M", "L"]);
    expect(fetchMock).toHaveBeenCalledTimes(3);
});

test("Reload selected history on range changes and resume, stop polling while hidden", async () => {
    monitoring.setActive(true);
    await vi.advanceTimersByTimeAsync(0);
    for (const [i, range] of ["1h", "24h", "31d"].entries()) {
        document.querySelectorAll(".monitorHeader button")[i].click();
        await vi.advanceTimersByTimeAsync(0);
        expect(fetchMock.mock.lastCall[0]).toBe(`api/v2/monitoring/history?range=${range}`);
    }
    const hidden = vi.spyOn(document, "hidden", "get").mockReturnValue(true);
    document.dispatchEvent(new Event("visibilitychange"));
    await vi.advanceTimersByTimeAsync(10000);
    expect(fetchMock).toHaveBeenCalledTimes(6);
    hidden.mockRestore();
    document.dispatchEvent(new Event("visibilitychange"));
    await vi.advanceTimersByTimeAsync(0);
    expect(fetchMock).toHaveBeenCalledTimes(8);
    monitoring.setActive(false);
    await vi.advanceTimersByTimeAsync(10000);
    expect(fetchMock).toHaveBeenCalledTimes(8);
});

test.each([403, 404])("Stop polling on HTTP %i", async (status) => {
    fetchMock.mockResolvedValue({ ok: false, status: status });
    monitoring.setActive(true);
    await vi.advanceTimersByTimeAsync(15000);
    expect(fetchMock).toHaveBeenCalledTimes(1);
    expect(document.querySelector(".monitorStatus").textContent).toMatch(/expired|unavailable/u);
});

test("Recover from a connection failure without overlapping a pending request", async () => {
    const pending = Promise.withResolvers();
    fetchMock.mockReturnValueOnce(pending.promise);
    monitoring.setActive(true);
    await vi.advanceTimersByTimeAsync(15000);
    expect(fetchMock).toHaveBeenCalledTimes(1);
    pending.reject(new TypeError("offline"));
    await vi.advanceTimersByTimeAsync(5000);
    expect(fetchMock.mock.lastCall[0]).toBe("api/v2/monitoring/history?range=1h");
    expect(document.querySelector(".monitorStatus").textContent).toBe("");
});
