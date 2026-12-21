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

/// The pure seams behind the configurator's New Blank Hard Disc affordance:
/// parsing the server's template list, classifying a create outcome from the
/// CLI's sentence, the menu-gating rule, and the `.dat` naming guard.
final class BlankHardDiscTests: XCTestCase {

    // MARK: - Template list parsing

    func testParsesTemplatesInOrder() {
        let jsonl = """
        {"label":"Acorn ADFS 10 MB","size_bytes":10002432}
        {"label":"Acorn ADFS 20 MB","size_bytes":20004864}
        {"label":"Acorn ADFS 30 MB","size_bytes":30007296}
        """
        let templates = BlankHardDiscParsing.templates(fromJSONL: jsonl)
        XCTAssertEqual(templates.map(\.label),
                       ["Acorn ADFS 10 MB", "Acorn ADFS 20 MB", "Acorn ADFS 30 MB"])
        XCTAssertEqual(templates.first?.sizeBytes, 10002432)
    }

    func testSkipsUndecodableLines() {
        let jsonl = """
        {"label":"Acorn ADFS 10 MB","size_bytes":10002432}
        not json
        {"label":"Acorn ADFS 20 MB","size_bytes":20004864}
        """
        let templates = BlankHardDiscParsing.templates(fromJSONL: jsonl)
        XCTAssertEqual(templates.map(\.label), ["Acorn ADFS 10 MB", "Acorn ADFS 20 MB"])
    }

    func testEmptyOutputYieldsNoTemplates() {
        XCTAssertTrue(BlankHardDiscParsing.templates(fromJSONL: "").isEmpty)
    }

    // MARK: - Menu gating

    func testSubmenuShownOnlyWhenTemplatesExist() {
        XCTAssertFalse(BlankHardDiscMenu.showsNewBlankSubmenu(templates: []))
        XCTAssertTrue(BlankHardDiscMenu.showsNewBlankSubmenu(
            templates: [BlankHardDisc(label: "Acorn ADFS 10 MB", sizeBytes: 10002432)]))
    }

    // MARK: - Create outcome classification

    func testCreateSuccessTakesTheTrimmedPath() {
        let result = BlankHardDiscParsing.createResult(
            stdout: "/Users/me/discs/data.dat\n", error: nil)
        guard case .success(let path) = result else { return XCTFail("expected success") }
        XCTAssertEqual(path, "/Users/me/discs/data.dat")
    }

    func testCreateSuccessWithNoPathIsAWriteFailure() {
        let result = BlankHardDiscParsing.createResult(stdout: "   \n", error: nil)
        guard case .failure(let error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.kind, .writeFailed)
    }

    func testWrongExtensionClassifiedAndSentenceKept() {
        let result = BlankHardDiscParsing.createResult(
            stdout: "", error: "Error: destination must end in .dat: /Users/me/discs/data.img")
        guard case .failure(let error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.kind, .wrongExtension)
        // The leading "Error: " is stripped; the server's sentence is kept whole.
        XCTAssertEqual(error.message, "destination must end in .dat: /Users/me/discs/data.img")
    }

    func testDestinationExistsClassified() {
        let result = BlankHardDiscParsing.createResult(
            stdout: "", error: "Error: destination already exists: /Users/me/discs/data.dat")
        guard case .failure(let error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.kind, .destinationExists)
        XCTAssertEqual(error.message, "destination already exists: /Users/me/discs/data.dat")
    }

    func testUnknownLabelClassified() {
        let result = BlankHardDiscParsing.createResult(
            stdout: "", error: "Error: no blank hard disc named 'Nope'")
        guard case .failure(let error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.kind, .unknownLabel)
    }

    func testUnclassifiedSentenceIsAWriteFailure() {
        let result = BlankHardDiscParsing.createResult(
            stdout: "", error: "Error: could not write the disc image")
        guard case .failure(let error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.kind, .writeFailed)
        XCTAssertEqual(error.message, "could not write the disc image")
    }

    func testStrippingErrorPrefixLeavesAPlainSentenceAlone() {
        XCTAssertEqual(BlankHardDiscParsing.strippingErrorPrefix("just a sentence"),
                       "just a sentence")
        XCTAssertEqual(BlankHardDiscParsing.strippingErrorPrefix("  Error: trimmed \n"),
                       "trimmed")
    }

    // MARK: - .dat naming guard

    func testNamingKeepsADatPath() {
        let url = URL(fileURLWithPath: "/Users/me/discs/data.dat")
        XCTAssertEqual(HardDiscImageNaming.url(forChosen: url).path, "/Users/me/discs/data.dat")
    }

    func testNamingIsCaseInsensitiveOnTheExtension() {
        let url = URL(fileURLWithPath: "/Users/me/discs/data.DAT")
        // Already a .dat (case-insensitively); not doubled.
        XCTAssertEqual(HardDiscImageNaming.url(forChosen: url).path, "/Users/me/discs/data.DAT")
    }

    func testNamingAppendsDatWhenMissingOrWrong() {
        XCTAssertEqual(
            HardDiscImageNaming.url(forChosen: URL(fileURLWithPath: "/Users/me/discs/data")).path,
            "/Users/me/discs/data.dat")
        XCTAssertEqual(
            HardDiscImageNaming.url(forChosen: URL(fileURLWithPath: "/Users/me/discs/data.img")).path,
            "/Users/me/discs/data.img.dat")
    }
}
