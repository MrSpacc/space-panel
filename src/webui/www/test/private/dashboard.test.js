/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { readFileSync } from "node:fs";
import { afterEach, expect, test, vi } from "vitest";

import "../../private/scripts/dashboard.js";

const template = readFileSync(new URL("../../private/index.html", import.meta.url), "utf8");

const mountTabs = () => {
    const parsedTemplate = new DOMParser().parseFromString(template, "text/html");
    const tabList = document.importNode(parsedTemplate.getElementById("mainWindowTabsList"), true);
    document.body.append(tabList);

    const { initializeTabs, selectTab } = window.qBittorrent.Dashboard;
    const activateTab = vi.fn(tabId => selectTab(tabList, tabId));
    initializeTabs(tabList, activateTab);
    return { tabList, activateTab };
};

const expectSelectedTab = (tabList, selectedId) => {
    const tabs = Array.from(tabList.querySelectorAll("button[role=tab]"));
    expect(tabs.filter(tab => tab.getAttribute("aria-selected") === "true").map(tab => tab.id)).toEqual([selectedId]);
    expect(tabs.filter(tab => tab.tabIndex === 0).map(tab => tab.id)).toEqual([selectedId]);
    expect(tabList.querySelector("li.selected > button").id).toBe(selectedId);
};

afterEach(() => {
    document.getElementById("mainWindowTabsList")?.remove();
});

test("Dashboard tabs in the WebUI template can switch and reselect views", () => {
    const { tabList, activateTab } = mountTabs();

    expect(tabList.getAttribute("role")).toBe("tablist");
    expect(Array.from(tabList.querySelectorAll("button[role=tab]"), tab => tab.getAttribute("aria-controls"))).toEqual([
        "mainColumn", "searchTabColumn", "rssTabColumn", "logTabColumn"
    ]);
    expectSelectedTab(tabList, "transfersTabButton");

    document.querySelector("#rssTabButton img").click();
    expect(activateTab).toHaveBeenLastCalledWith("rssTabButton");
    expectSelectedTab(tabList, "rssTabButton");

    for (const id of ["searchTabButton", "rssTabButton", "logTabButton", "transfersTabButton", "searchTabButton"]) {
        document.getElementById(id).click();
        expect(activateTab).toHaveBeenLastCalledWith(id);
        expectSelectedTab(tabList, id);
    }
});

test("Keyboard navigation skips hidden tabs and keeps focus on the active tab", () => {
    const { tabList, activateTab } = mountTabs();
    const transfersTab = document.getElementById("transfersTabButton");
    const searchTab = document.getElementById("searchTabButton");
    const rssTab = document.getElementById("rssTabButton");
    const logTab = document.getElementById("logTabButton");
    searchTab.parentElement.classList.add("invisible");
    transfersTab.focus();

    const press = (key, destination) => {
        document.activeElement.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true }));
        expect(activateTab).toHaveBeenLastCalledWith(destination.id);
        expect(document.activeElement).toBe(destination);
        expectSelectedTab(tabList, destination.id);
    };

    press("ArrowRight", rssTab);
    press("End", logTab);
    press("ArrowRight", transfersTab);
    press("ArrowLeft", logTab);
    press("Home", transfersTab);
});
