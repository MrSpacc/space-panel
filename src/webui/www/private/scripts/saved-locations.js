/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
"use strict";

window.qBittorrent ??= {};
window.qBittorrent.SavedLocations = Object.freeze({
    normalize: (value) => {
        const paths = Array.isArray(value) ? value : String(value ?? "").split("\n");
        return [...new Set(paths.filter(path => typeof path === "string").map(path => path.trim()).filter(path => path.length > 0))];
    }
});
