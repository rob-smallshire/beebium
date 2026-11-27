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

/// Tests for the occupied-row presentation of a borrowed disc: the library id
/// is what distinguishes it from the user's own file, and the badge's title
/// prefers the manifest title.
final class BorrowedDiscPresentationTests: XCTestCase {
    func testFileBackedDiscIsNotBorrowed() {
        var drive = Beebium_DriveStatus()
        drive.discName = "MYGAME"
        drive.discURL = "file:///discs/mygame.ssd"
        XCTAssertFalse(drive.isBorrowedFromLibrary)
    }

    func testDiscWithLibraryIdIsBorrowed() {
        var drive = Beebium_DriveStatus()
        drive.libraryID = "hybrid-music-5000-system-4"
        drive.libraryTitle = "Hybrid Music 5000 System Disc 4"
        drive.discName = "Hybrid Music 5000 System Disc 4"
        XCTAssertTrue(drive.isBorrowedFromLibrary)
    }

    func testBorrowedTitlePrefersTheLibraryTitle() {
        var drive = Beebium_DriveStatus()
        drive.libraryID = "acorn-welcome"
        drive.libraryTitle = "Acorn Welcome Disc 1.22"
        drive.discName = "WELCOME"
        XCTAssertEqual(drive.borrowedDiscTitle, "Acorn Welcome Disc 1.22")
    }

    func testBorrowedTitleFallsBackToDiscName() {
        // The server fills disc_name with the title too, so a borrowed disc that
        // somehow arrives without library_title still reads correctly.
        var drive = Beebium_DriveStatus()
        drive.libraryID = "acorn-welcome"
        drive.discName = "Acorn Welcome Disc 1.22"
        XCTAssertEqual(drive.borrowedDiscTitle, "Acorn Welcome Disc 1.22")
    }
}
