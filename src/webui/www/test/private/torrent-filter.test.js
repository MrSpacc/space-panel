/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

import { afterEach, expect, test } from "vitest";

import "../../private/scripts/client-data.js";
import "../../private/scripts/localpreferences.js";
import "../../private/scripts/dynamicTable.js";

afterEach(() => {
    document.getElementById("torrentFilterFixture")?.remove();
});

test("Invalid regular expressions yield no torrent hashes for filtered actions", () => {
    const fixture = document.createElement("div");
    fixture.id = "torrentFilterFixture";
    fixture.innerHTML = `
        <input type="text" id="torrentsFilterInput" value="[">
        <input type="checkbox" id="torrentsFilterRegexBox" checked>
    `;
    document.body.append(fixture);

    const torrentsTable = new window.qBittorrent.DynamicTable.TorrentsTable();
    torrentsTable.rows = new Map([["example", { rowId: "example" }]]);

    expect(torrentsTable.getFilteredTorrentsHashes("all", "all", "all", "all")).toEqual([]);
});
