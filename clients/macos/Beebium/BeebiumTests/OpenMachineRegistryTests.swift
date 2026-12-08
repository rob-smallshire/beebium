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

/// Issue #337: window titles of open saved machines that share a name gain the
/// distinguishing folder, and revert when the clash ends. Paths outside the
/// home folder keep the test independent of where it runs.
@MainActor
final class OpenMachineRegistryTests: XCTestCase {

    private let dash = "\u{2014}"

    // Token owners kept alive for the test: ObjectIdentifier is only stable
    // while its object lives, so a freed NSObject could alias another.
    private var owners: [NSObject] = []
    private func token() -> ObjectIdentifier {
        let owner = NSObject()
        owners.append(owner)
        return ObjectIdentifier(owner)
    }

    override func tearDown() {
        owners.removeAll()
        super.tearDown()
    }

    func testLoneSavedMachineKeepsPlainTitle() {
        let registry = OpenMachineRegistry()
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite")
    }

    func testTwoSavedMachinesOfOneNameGainTheirFolders() {
        let registry = OpenMachineRegistry()
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/B/Elite.beebium-machine")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite \(dash) A")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/B/Elite.beebium-machine"), "Elite \(dash) B")
    }

    func testDifferentlyNamedMachinesDoNotDisambiguate() {
        let registry = OpenMachineRegistry()
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        registry.setSavedMachine(token: token(), name: "Snapper",
                                 dirpath: "/machines/B/Snapper.beebium-machine")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite")
    }

    func testTitleRevertsWhenTheClashingWindowCloses() {
        let registry = OpenMachineRegistry()
        let first = token()
        let second = token()
        registry.setSavedMachine(token: first, name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        registry.setSavedMachine(token: second, name: "Elite",
                                 dirpath: "/machines/B/Elite.beebium-machine")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite \(dash) A")

        registry.remove(token: second)
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite")
    }

    func testTwoWindowsOntoTheSameMachineAreNotAClash() {
        // Same directory under two tokens is one machine, not two of a name:
        // no folder is shown.
        let registry = OpenMachineRegistry()
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        registry.setSavedMachine(token: token(), name: "Elite",
                                 dirpath: "/machines/A/Elite.beebium-machine")
        XCTAssertEqual(registry.title(name: "Elite",
                                      dirpath: "/machines/A/Elite.beebium-machine"), "Elite")
    }
}
