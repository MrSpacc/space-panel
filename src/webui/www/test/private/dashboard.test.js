/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, expect, test, vi } from "vitest";

import "../../private/scripts/dashboard.js";

import template from "../../private/index.html?raw";

const mountTabs = () => {
    const parsedTemplate = document.createElement("template");
    parsedTemplate.innerHTML = template;
    const tabList = document.importNode(parsedTemplate.content.getElementById("mainWindowTabsList"), true);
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
        "homePanel", "sitesPanel", "monitoringPanel", "securityPanel", "mainColumn"
    ]);
    expectSelectedTab(tabList, "homeTabButton");

    for (const id of ["sitesTabButton", "monitoringTabButton", "securityTabButton", "transfersTabButton", "homeTabButton"]) {
        document.getElementById(id).click();
        expect(activateTab).toHaveBeenLastCalledWith(id);
        expectSelectedTab(tabList, id);
    }
});

test("Keyboard navigation skips hidden tabs and keeps focus on the active tab", () => {
    const { tabList, activateTab } = mountTabs();
    const transfersTab = document.getElementById("transfersTabButton");
    const securityTab = document.getElementById("securityTabButton");
    document.getElementById("monitoringTabButton").parentElement.classList.add("invisible");
    document.getElementById("sitesTabButton").focus();

    const press = (key, destination) => {
        document.activeElement.dispatchEvent(new KeyboardEvent("keydown", { key: key, bubbles: true, cancelable: true }));
        expect(activateTab).toHaveBeenLastCalledWith(destination.id);
        expect(document.activeElement).toBe(destination);
        expectSelectedTab(tabList, destination.id);
    };

    press("ArrowRight", securityTab);
    press("End", transfersTab);
    press("ArrowRight", document.getElementById("homeTabButton"));
    press("ArrowLeft", transfersTab);
    press("Home", document.getElementById("homeTabButton"));
});

test.each(["search", "rss", "log", "unknown", "home", "sites", "transfers", "monitoring", "security"])("Restore saved view %s or fall back to home", (view) => {
    const { tabList } = mountTabs();
    window.qBittorrent.Dashboard.restoreTab(tabList, view);
    const expected = ["sites", "transfers", "monitoring", "security"].includes(view) ? view : "home";
    expectSelectedTab(tabList, `${expected}TabButton`);
});
