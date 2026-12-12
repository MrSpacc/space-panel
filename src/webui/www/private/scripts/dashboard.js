/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Dashboard = (() => {
    const getTabs = (tabList) => [...tabList.querySelectorAll("button[role=tab]")];

    const selectTab = (tabList, tabId) => {
        for (const tab of getTabs(tabList)) {
            const selected = (tab.id === tabId);
            tab.setAttribute("aria-selected", selected.toString());
            tab.tabIndex = selected ? 0 : -1;
            tab.parentElement.classList.toggle("selected", selected);
        }
    };

    const restoreTab = (tabList, savedTab) => {
        // Older profiles may refer to a section that is no longer available.
        const tabs = getTabs(tabList);
        const tab = tabs.find(button => button.dataset.view === savedTab) ?? tabs[0];
        tab.click();
    };

    const initializeTabs = (tabList, activateTab) => {
        tabList.addEventListener("click", (event) => {
            const tab = event.target.closest("button[role=tab]");
            if (tab !== null)
                activateTab(tab.id);
        });

        tabList.addEventListener("keydown", (event) => {
            const tabs = getTabs(tabList).filter(tab => !tab.parentElement.classList.contains("invisible"));
            const current = tabs.indexOf(event.target);
            if (current < 0)
                return;

            let next;
            switch (event.key) {
                case "ArrowLeft":
                case "ArrowRight": {
                    const rtl = getComputedStyle(tabList).direction === "rtl";
                    const forward = (event.key === "ArrowRight") !== rtl;
                    next = (current + (forward ? 1 : -1) + tabs.length) % tabs.length;
                    break;
                }
                case "Home":
                    next = 0;
                    break;
                case "End":
                    next = tabs.length - 1;
                    break;
                default:
                    return;
            }

            event.preventDefault();
            tabs[next].focus();
            activateTab(tabs[next].id);
        });
    };

    return Object.freeze({ initializeTabs, restoreTab, selectTab });
})();
