/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
import { expect, test } from "vitest";
import "../../private/scripts/saved-locations.js";

test("Saved locations preserve paths with spaces, remove duplicates and support empty preferences", () => {
    const { normalize } = window.qBittorrent.SavedLocations;
    expect(normalize("/media/film\n/media/book\n /media/film \n\n/media/My Books")).toEqual([
        "/media/film", "/media/book", "/media/My Books"
    ]);
    expect(normalize(undefined)).toEqual([]);
    expect(normalize(["/media/film", 17, null, "/media/book"])).toEqual(["/media/film", "/media/book"]);
});
