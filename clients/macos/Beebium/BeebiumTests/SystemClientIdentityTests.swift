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
import GRPC
@testable import Beebium

/// The seam both the SetMachineName response and the IDENTITY_CHANGED status
/// event use to update the published identity: the plain name reaches the
/// window title, the rendered description reaches the subtitle, and the
/// description template seeds a description editor -- all through
/// `updateIdentity`.
@MainActor
final class SystemClientIdentityTests: XCTestCase {

    func testUpdateIdentityPublishesNameDescriptionAndTemplate() {
        let client = SystemClient()

        var identity = Beebium_MachineIdentity()
        identity.uuid = "abc-123"
        identity.name = "Model B (Disc) #1"
        identity.description_p = "Station 83 (AUN, Model B)"
        identity.descriptionTemplate = "Station {econet-station} (AUN, Model B)"
        identity.modelType = "ModelB"
        identity.modelName = "BBC Model B"

        client.updateIdentity(identity)

        // machineName drives the window title (plain); machineDescription drives
        // the subtitle (rendered); machineDescriptionTemplate seeds the editor.
        XCTAssertEqual(client.machineName, "Model B (Disc) #1")
        XCTAssertEqual(client.machineDescription, "Station 83 (AUN, Model B)")
        XCTAssertEqual(client.machineDescriptionTemplate,
                       "Station {econet-station} (AUN, Model B)")
        XCTAssertEqual(client.machineUUID, "abc-123")
        XCTAssertEqual(client.machineDisplayName, "BBC Model B")
    }

    func testUpdateIdentityReplacesNameAndDescriptionOnChange() {
        // A rename or a re-render sends new values on the same machine; the
        // published fields must follow rather than stay on the first value.
        let client = SystemClient()

        var first = Beebium_MachineIdentity()
        first.uuid = "u"
        first.name = "Model B (Disc) #1"
        first.description_p = "Station 80 (AUN, Model B)"
        client.updateIdentity(first)
        XCTAssertEqual(client.machineName, "Model B (Disc) #1")
        XCTAssertEqual(client.machineDescription, "Station 80 (AUN, Model B)")

        var renamed = first
        renamed.name = "Girton"
        renamed.description_p = ""
        renamed.descriptionTemplate = ""
        client.updateIdentity(renamed)

        XCTAssertEqual(client.machineName, "Girton")
        XCTAssertEqual(client.machineDescription, "")
        XCTAssertEqual(client.machineDescriptionTemplate, "")
    }

    func testReadyEventAppliesItsIdentitySoSubscriptionOrderDoesNotMatter() {
        // READY now carries the machine's identity at subscription. A client
        // that subscribes after a rename it never saw must adopt the name READY
        // brings, exactly as an IDENTITY_CHANGED would, so the order of
        // GetSystemInfo and the subscription no longer matters.
        let client = SystemClient()

        var identity = Beebium_MachineIdentity()
        identity.uuid = "u"
        identity.name = "Girton"
        identity.description_p = "Station 84 (AUN, Model B)"
        identity.descriptionTemplate = "Station {econet-station} (AUN, Model B)"
        identity.modelType = "ModelB"
        identity.modelName = "BBC Model B"

        var event = Beebium_ServerStatusEvent()
        event.status = .serverStatusReady
        event.identity = identity

        client.handleStatusEvent(event)

        XCTAssertEqual(client.machineName, "Girton")
        XCTAssertEqual(client.machineDescription, "Station 84 (AUN, Model B)")
        XCTAssertEqual(client.machineDescriptionTemplate,
                       "Station {econet-station} (AUN, Model B)")
        XCTAssertEqual(client.machineUUID, "u")
        XCTAssertEqual(client.machineDisplayName, "BBC Model B")
    }

    func testReadyEventWithoutIdentityLeavesTheNameUntouched() {
        // A READY that carries no identity (an older server, or simply a repeat)
        // must not wipe the name already shown.
        let client = SystemClient()

        var identity = Beebium_MachineIdentity()
        identity.name = "Girton"
        client.updateIdentity(identity)

        var event = Beebium_ServerStatusEvent()
        event.status = .serverStatusReady
        client.handleStatusEvent(event)

        XCTAssertEqual(client.machineName, "Girton")
    }
}

/// Mapping a SetMachineName failure to a rename error: ALREADY_EXISTS names the
/// attempted name, INVALID_ARGUMENT keeps the server's message, anything else is
/// a plain failure. Pure.
final class SystemClientRenameErrorTests: XCTestCase {

    func testAlreadyExistsNamesTheAttemptedName() {
        let error = SystemClient.renameError(
            from: GRPCStatus(code: .alreadyExists, message: "exists"),
            attemptedName: "Elite Server")
        XCTAssertEqual(error, .nameInUse(attempted: "Elite Server"))
        XCTAssertEqual(error.errorDescription,
                       "A machine named \"Elite Server\" already exists in this folder.")
    }

    func testInvalidArgumentLeadsWithASentenceAndKeepsTheServerDetail() {
        let error = SystemClient.renameError(
            from: GRPCStatus(code: .invalidArgument, message: "a name cannot contain '/'"),
            attemptedName: "a/b")
        XCTAssertEqual(error, .invalidName("a name cannot contain '/'"))
        XCTAssertEqual(error.errorDescription,
                       "That name can't be used: a name cannot contain '/'.")
    }

    func testInvalidArgumentIsAWholeSentenceWhenTheServerIsSilent() {
        let error = SystemClient.renameError(
            from: GRPCStatus(code: .invalidArgument, message: nil),
            attemptedName: "")
        XCTAssertEqual(error, .invalidName(""))
        XCTAssertEqual(error.errorDescription, "That name can't be used.")
    }

    func testOtherStatusesAreAPlainFailure() {
        let error = SystemClient.renameError(
            from: GRPCStatus(code: .internalError, message: "boom"),
            attemptedName: "x")
        XCTAssertEqual(error, .failed("boom"))
        XCTAssertEqual(error.errorDescription, "Couldn't rename the machine: boom.")
    }

    func testANonGRPCErrorIsAPlainFailure() {
        struct SomeError: Error, LocalizedError { var errorDescription: String? { "nope" } }
        XCTAssertEqual(
            SystemClient.renameError(from: SomeError(), attemptedName: "x"),
            .failed("nope"))
    }
}

/// Mapping a MoveMachine failure to a move error: ALREADY_EXISTS names the
/// attempted name, NOT_FOUND is a missing parent, INVALID_ARGUMENT keeps the
/// server's message, anything else is a plain failure. Pure.
final class SystemClientMoveErrorTests: XCTestCase {

    func testAlreadyExistsNamesTheAttemptedName() {
        let error = SystemClient.moveError(
            from: GRPCStatus(code: .alreadyExists, message: "exists"),
            attemptedName: "Elite Server")
        XCTAssertEqual(error, .destinationExists(attemptedName: "Elite Server"))
        XCTAssertEqual(error.errorDescription,
                       "A machine named \"Elite Server\" already exists in that folder.")
    }

    func testNotFoundIsAMissingParent() {
        XCTAssertEqual(
            SystemClient.moveError(
                from: GRPCStatus(code: .notFound, message: "no such folder"),
                attemptedName: "x"),
            .parentNotFound)
    }

    func testInvalidArgumentLeadsWithASentenceAndKeepsTheServerDetail() {
        let error = SystemClient.moveError(
            from: GRPCStatus(code: .invalidArgument, message: "destination is inside the machine"),
            attemptedName: "x")
        XCTAssertEqual(error, .invalidDestination("destination is inside the machine"))
        XCTAssertEqual(error.errorDescription,
                       "That location can't be used: destination is inside the machine.")
    }

    func testInvalidArgumentIsAWholeSentenceWhenTheServerIsSilent() {
        let error = SystemClient.moveError(
            from: GRPCStatus(code: .invalidArgument, message: nil),
            attemptedName: "x")
        XCTAssertEqual(error, .invalidDestination(""))
        XCTAssertEqual(error.errorDescription, "That location can't be used.")
    }

    func testOtherStatusesAreAPlainFailure() {
        let error = SystemClient.moveError(
            from: GRPCStatus(code: .internalError, message: "boom"),
            attemptedName: "x")
        XCTAssertEqual(error, .failed("boom"))
        XCTAssertEqual(error.errorDescription, "Couldn't move the machine: boom.")
    }
}
