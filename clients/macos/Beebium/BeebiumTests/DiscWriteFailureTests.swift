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

/// The disc write-back failure the server reports (#375): the drive's row shows
/// the server's sentence while the image cannot be written and drops it when it
/// clears, the field reaches a drive both at stream start (status) and on an
/// event, and a safe eject refused because the changes cannot be written offers
/// Force Eject. All tested as pure values and functions, without a server.
final class DiscWriteFailureTests: XCTestCase {

    // MARK: - The row's show / clear decision (the field by status)

    func testADriveWithAWriteFailureSentenceShowsTheWarning() {
        // A DriveStatus carrying the sentence -- as it arrives in the initial
        // GetDriveStatus -- reads as a write failure, so the row warns.
        var drive = Beebium_DriveStatus()
        drive.writeFailure = "The disc image GAME.ssd could not be written: "
            + "No such file or directory. Changes since then are held in memory."
        XCTAssertTrue(drive.hasWriteFailure)
    }

    func testADriveWithNoWriteFailureDoesNotWarn() {
        var drive = Beebium_DriveStatus()
        drive.discName = "GAME"
        XCTAssertFalse(drive.hasWriteFailure)
    }

    // MARK: - Applying the field by event (show, then clear)

    func testApplyingAWriteFailureShowsItOnTheNamedDriveOnly() {
        let drives = [Beebium_DriveStatus(), Beebium_DriveStatus()]
        let sentence = "The disc image could not be written: permission denied."
        let updated = DiscClient.applyingWriteFailure(sentence, toDrive: 0, in: drives)
        XCTAssertEqual(updated[0].writeFailure, sentence)
        XCTAssertTrue(updated[0].hasWriteFailure)
        // Drive 1 is untouched: a failure on one drive does not warn the other.
        XCTAssertFalse(updated[1].hasWriteFailure)
    }

    func testApplyingAnEmptySentenceClearsAnExistingWarning() {
        var drive = Beebium_DriveStatus()
        drive.writeFailure = "could not be written"
        let cleared = DiscClient.applyingWriteFailure("", toDrive: 0, in: [drive])
        XCTAssertFalse(cleared[0].hasWriteFailure)
        XCTAssertEqual(cleared[0].writeFailure, "")
    }

    func testApplyingToAnOutOfRangeDriveIsANoOp() {
        let drives = [Beebium_DriveStatus()]
        let unchanged = DiscClient.applyingWriteFailure("x", toDrive: 5, in: drives)
        XCTAssertEqual(unchanged.count, 1)
        XCTAssertFalse(unchanged[0].hasWriteFailure)
    }

    // MARK: - A refused eject offers Force Eject only for a write-back failure

    func testWriteFailedRefusalOffersForceEject() {
        XCTAssertTrue(EjectForceOffer.shouldOfferAfterRefusal(kind: .writeFailed))
    }

    func testOtherEjectRefusalsDoNotOfferForceEjectUpFront() {
        // These keep the existing behaviour, where Force Eject appears only once
        // a safe eject has been waiting on a busy drive.
        for kind in [Beebium_DiscErrorKind.noDisc, .invalidDrive,
                     .noController, .unspecified] {
            XCTAssertFalse(EjectForceOffer.shouldOfferAfterRefusal(kind: kind),
                           "\(kind) must not offer Force Eject up front")
        }
    }
}
