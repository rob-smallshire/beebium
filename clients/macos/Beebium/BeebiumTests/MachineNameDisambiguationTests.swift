// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

import XCTest
@testable import Beebium

/// Issue #337: same-named saved machines are told apart by where they live. The
/// edge cases here are the ones agreed with the Linux client, which follows the
/// same rule: a shared parent name, one path a prefix of another, and paths
/// under the home folder.
final class MachineNameDisambiguationTests: XCTestCase {

    private let home = "/Users/rjs"

    private func machine(_ relativeOrAbsolute: String) -> String {
        relativeOrAbsolute
    }

    // MARK: - folderSuffixes (a clashing group in, a suffix per path out)

    func testLonePathHasNoSuffix() {
        let only = "/Users/rjs/BBC/Elite.beebium-machine"
        XCTAssertEqual(MachineNameDisambiguation.folderSuffixes(forDirpaths: [only], home: home),
                       [only: ""])
    }

    func testDistinctParentsShowTheParentFolder() {
        let a = "/Users/rjs/BBC/Games/Elite.beebium-machine"
        let b = "/Users/rjs/Work/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b], home: home)
        XCTAssertEqual(suffixes[a], "Games")
        XCTAssertEqual(suffixes[b], "Work")
    }

    func testSharedParentNameGrowsToTheGrandparent() {
        // Both parents are "Games"; the grandparent is what tells them apart.
        let a = "/Users/rjs/BBC/Games/Elite.beebium-machine"
        let b = "/Users/rjs/Other/Games/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b], home: home)
        XCTAssertEqual(suffixes[a], "BBC/Games")
        XCTAssertEqual(suffixes[b], "Other/Games")
    }

    func testHomeFolderShownAsTilde() {
        // One machine sits directly in the home folder, the other a level down:
        // the home folder is "~" and the other its own folder (also the
        // one-path-a-prefix-of-another case -- home is an ancestor of Sub).
        let a = "/Users/rjs/Elite.beebium-machine"
        let b = "/Users/rjs/Sub/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b], home: home)
        XCTAssertEqual(suffixes[a], "~")
        XCTAssertEqual(suffixes[b], "Sub")
    }

    func testChildOfHomeShownUnderTilde() {
        // Two machines each a level under home, same parent name "Games": the
        // trailing path grows to include "~".
        let a = "/Users/rjs/Games/Elite.beebium-machine"
        let b = "/Users/rjs/BBC/Games/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b], home: home)
        XCTAssertEqual(suffixes[a], "~/Games")
        XCTAssertEqual(suffixes[b], "BBC/Games")
    }

    func testPathsOutsideHomeKeepTheirOwnFolders() {
        let a = "/Volumes/Disk/Elite.beebium-machine"
        let b = "/Users/rjs/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b], home: home)
        XCTAssertEqual(suffixes[a], "Disk")
        XCTAssertEqual(suffixes[b], "~")
    }

    func testThreeWayClashEachResolvesToTheShortestUniqueSuffix() {
        let a = "/Users/rjs/BBC/Games/Elite.beebium-machine"
        let b = "/Users/rjs/Other/Games/Elite.beebium-machine"
        let c = "/Users/rjs/Work/Elite.beebium-machine"
        let suffixes = MachineNameDisambiguation.folderSuffixes(forDirpaths: [a, b, c], home: home)
        XCTAssertEqual(suffixes[a], "BBC/Games")
        XCTAssertEqual(suffixes[b], "Other/Games")
        XCTAssertEqual(suffixes[c], "Work")   // its parent "Work" is already unique
    }

    // MARK: - suffixesByID (grouping by name)

    func testUniqueNamesGetNoSuffixAndClashingOnesDo() {
        let items = [
            MachineNameDisambiguation.Item(id: 1, name: "Elite",
                                           dirpath: "/Users/rjs/A/Elite.beebium-machine"),
            MachineNameDisambiguation.Item(id: 2, name: "Elite",
                                           dirpath: "/Users/rjs/B/Elite.beebium-machine"),
            MachineNameDisambiguation.Item(id: 3, name: "Snapper",
                                           dirpath: "/Users/rjs/A/Snapper.beebium-machine"),
        ]
        let byID = MachineNameDisambiguation.suffixesByID(items, home: home)
        XCTAssertEqual(byID[1], "A")
        XCTAssertEqual(byID[2], "B")
        XCTAssertEqual(byID[3], "")   // unique name -> no path
    }
}
