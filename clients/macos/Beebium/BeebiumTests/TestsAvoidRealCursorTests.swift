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

/// A durable guard for the rule that no test may ever hide, move or dissociate
/// the user's real cursor (docs/discussion/pointing-devices.md section 6).
///
/// Everything that touches the real cursor lives behind the `HostPointer` seam,
/// whose production conformance is file-private so a test cannot name it. This
/// check backs that up directly: it fails if any file under `BeebiumTests/`
/// names one of the AppKit / CoreGraphics calls that hide, warp or dissociate
/// the cursor or post a synthetic event. It scans the test sources on disk, so
/// it catches a new test that reaches for them however it does so.
final class TestsAvoidRealCursorTests: XCTestCase {

    func testNoTestNamesARealCursorCall() throws {
        // The calls the pointing-devices design forbids in any client test.
        let forbidden = [
            "NSCursor",
            "CGAssociateMouseAndMouseCursorPosition",
            "CGWarpMouseCursorPosition",
            "CGEventPost",
        ]

        let fileManager = FileManager.default
        let selfPath = URL(fileURLWithPath: #filePath).resolvingSymlinksInPath().path
        let testsDirectory = URL(fileURLWithPath: #filePath).deletingLastPathComponent()

        guard let enumerator = fileManager.enumerator(
            at: testsDirectory, includingPropertiesForKeys: nil) else {
            return XCTFail("could not enumerate the test sources at \(testsDirectory.path)")
        }

        var scanned = 0
        for case let url as URL in enumerator where url.pathExtension == "swift" {
            // This guard itself names the forbidden calls, as the patterns it
            // searches for; skip it so it does not flag itself.
            if url.resolvingSymlinksInPath().path == selfPath { continue }
            let source = try String(contentsOf: url, encoding: .utf8)
            for token in forbidden where source.contains(token) {
                XCTFail("\(url.lastPathComponent) names \(token); no test may touch the real cursor")
            }
            scanned += 1
        }

        XCTAssertGreaterThan(scanned, 0, "the guard scanned no test files; the path is wrong")
    }
}
