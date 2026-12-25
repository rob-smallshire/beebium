// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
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

/// The server-version notice sentence of spec 4.2a (#390): a client says, in a
/// sentence, when the server it uses is a different version than the client
/// itself. It is a notice, never a refusal, so these pin only the sentence (or
/// its absence); the places it is shown carry no logic of their own.
final class ServerVersionNoticeTests: XCTestCase {

    func testMatchingVersionsGiveNoNotice() {
        XCTAssertNil(PresetManager.serverVersionNotice(
            serverVersion: "0.29.0", appVersion: "0.29.0"))
    }

    func testDifferentVersionsNameBoth() {
        // The spec's own example sentence, verbatim.
        XCTAssertEqual(
            PresetManager.serverVersionNotice(serverVersion: "0.28.1", appVersion: "0.29.0"),
            "This server is Beebium 0.28.1; this app is 0.29.0.")
    }

    func testANewerServerThanTheAppStillReadsAsADifference() {
        XCTAssertEqual(
            PresetManager.serverVersionNotice(serverVersion: "0.30.0", appVersion: "0.29.0"),
            "This server is Beebium 0.30.0; this app is 0.29.0.")
    }

    func testEmptyServerVersionReadsAsAnOlderVersion() {
        // A server too old to report a version (spec: reads as "an older version").
        XCTAssertEqual(
            PresetManager.serverVersionNotice(serverVersion: "", appVersion: "0.29.0"),
            "This server is an older version of Beebium; this app is 0.29.0.")
    }

    func testSurroundingWhitespaceIsIgnoredWhenComparing() {
        // A banner-read version may arrive with stray whitespace; it must not be
        // mistaken for a difference from the trimmed app version.
        XCTAssertNil(PresetManager.serverVersionNotice(
            serverVersion: " 0.29.0 ", appVersion: "0.29.0"))
    }

    func testWhitespaceTrimmedInTheReportedSentence() {
        XCTAssertEqual(
            PresetManager.serverVersionNotice(serverVersion: " 0.28.1 ", appVersion: " 0.29.0 "),
            "This server is Beebium 0.28.1; this app is 0.29.0.")
    }

    // MARK: - Connect-to-Machine list (mDNS TXT `version` key)

    func testConnectListShowsNoNoticeWhenNoVersionWasAdvertised() {
        // A released server never sent a `version` TXT key; its absence must not
        // be reported as an older server (#390).
        XCTAssertNil(DiscoveryClient.versionNotice(discoveredVersion: nil, appVersion: "0.29.0"))
    }

    func testConnectListShowsNoNoticeWhenAdvertisedVersionMatches() {
        XCTAssertNil(DiscoveryClient.versionNotice(discoveredVersion: "0.29.0", appVersion: "0.29.0"))
    }

    func testConnectListNamesBothWhenAdvertisedVersionDiffers() {
        XCTAssertEqual(
            DiscoveryClient.versionNotice(discoveredVersion: "0.28.1", appVersion: "0.29.0"),
            "This server is Beebium 0.28.1; this app is 0.29.0.")
    }
}
