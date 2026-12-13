/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, expect, test, vi } from "vitest";

afterEach(() => {
    vi.restoreAllMocks();
    delete window.qBittorrent;
    delete document.documentElement.dataset.design;
    document.documentElement.classList.remove("dark");
});

test.each(["light", "dark", null])("Black overrides %s until another design is selected", async (scheme) => {
    vi.resetModules();
    const settings = { panel_design: "black", color_scheme: scheme };
    const query = { matches: false, addEventListener: vi.fn() };
    vi.spyOn(window, "matchMedia").mockReturnValue(query);
    window.qBittorrent = { ClientData: { get: key => settings[key] } };
    await import("../../private/scripts/color-scheme.js");
    const root = document.documentElement;
    expect(root.dataset.design).toBe("black");
    expect(root.classList.contains("dark")).toBe(true);
    const update = query.addEventListener.mock.calls[0][1];
    for (const matches of [true, false]) {
        query.matches = matches;
        update();
        expect(root.classList.contains("dark")).toBe(true);
    }
    settings.panel_design = "classic";
    window.qBittorrent.ColorScheme.update();
    expect(root.classList.contains("dark")).toBe(scheme === "dark");
    query.matches = true;
    update();
    expect(root.classList.contains("dark")).toBe(scheme !== "light");
});
