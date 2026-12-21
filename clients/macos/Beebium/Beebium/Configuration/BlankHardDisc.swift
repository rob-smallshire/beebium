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

import Foundation

/// One blank hard-disc template the server ships, as `list-blank-hard-discs`
/// reports it: a label the server owns ("Acorn ADFS 20 MB") and the image's
/// size. Nothing is hard-coded, so the configurator offers exactly what the
/// server has (section 9.3.1).
struct BlankHardDisc: Decodable, Equatable, Identifiable {
    let label: String
    let sizeBytes: Int

    var id: String { label }

    enum CodingKeys: String, CodingKey {
        case label
        case sizeBytes = "size_bytes"
    }
}

/// How creating a blank hard disc failed, classified from the server's own
/// message so the row can show a short marker and the full sentence. The same
/// four classes the floppy/tape path uses (`CreateDiscErrorKind`), but the
/// configurator reaches the server over the CLI, which prints a sentence rather
/// than an enum, so the class is read back from the sentence.
enum HardDiscCreateErrorKind: Equatable {
    case wrongExtension
    case destinationExists
    case unknownLabel
    case writeFailed

    /// The short inline marker, completed by the server's sentence beneath it.
    var markerLabel: String {
        switch self {
        case .wrongExtension: return "Wrong file type"
        case .destinationExists: return "Already exists"
        case .unknownLabel: return "No such template"
        case .writeFailed: return "Couldn't create disc"
        }
    }
}

/// A failure creating a blank hard disc: the server's sentence and its class.
struct HardDiscCreateError: Error, Equatable {
    /// The server's message, a full sentence, with any leading "Error: " removed.
    let message: String
    let kind: HardDiscCreateErrorKind
}

/// Pure decoding of the `list-blank-hard-discs` and `create-hard-disc` CLI
/// output, so the parse and the error classification are tested without running
/// a server.
enum BlankHardDiscParsing {
    /// The templates from `list-blank-hard-discs --format jsonl`: one
    /// BlankHardDisc per decodable line, in the order printed (the server emits
    /// them in label order). Undecodable lines are skipped.
    static func templates(fromJSONL jsonl: String) -> [BlankHardDisc] {
        jsonl.split(whereSeparator: \.isNewline).compactMap { raw in
            guard let data = raw.data(using: .utf8) else { return nil }
            return try? JSONDecoder().decode(BlankHardDisc.self, from: data)
        }
    }

    /// Classify a `create-hard-disc` outcome. `run` returns the created `.dat`
    /// path on stdout with a nil error, or the server's stderr sentence as the
    /// error on any non-zero exit. The sentence's wording is the wire contract
    /// (section 9.3.1), so the class is read from stable fragments of it.
    /// - Returns: the created `.dat` path, or a classified error.
    static func createResult(stdout: String, error: String?)
        -> Result<String, HardDiscCreateError> {
        if let error = error {
            let message = strippingErrorPrefix(error)
            return .failure(HardDiscCreateError(message: message, kind: classify(message)))
        }
        let path = stdout.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !path.isEmpty else {
            return .failure(HardDiscCreateError(
                message: "The server created no disc.", kind: .writeFailed))
        }
        return .success(path)
    }

    /// Drop a leading "Error: " the CLI prints, so the row shows the sentence.
    static func strippingErrorPrefix(_ text: String) -> String {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        let prefix = "Error: "
        return trimmed.hasPrefix(prefix) ? String(trimmed.dropFirst(prefix.count)) : trimmed
    }

    /// Read the error class from the server's sentence. The fragments match the
    /// server's messages: "must end in .dat", "already exists", "no blank hard
    /// disc named". Anything else is a write failure.
    static func classify(_ message: String) -> HardDiscCreateErrorKind {
        if message.contains("must end in .dat") { return .wrongExtension }
        if message.contains("already exists") { return .destinationExists }
        if message.contains("no blank hard disc named") { return .unknownLabel }
        return .writeFailed
    }
}

/// The composition of a hard-disc row's Browse menu, as a pure rule so the
/// gating is tested without a view.
enum BlankHardDiscMenu {
    /// Whether the row shows the New Blank Hard Disc submenu: only when the
    /// server shipped at least one template. In the configurator the server is
    /// this host's own executable, so its filesystem is shared and no further
    /// gate applies (unlike a running machine on a possibly-remote server); a
    /// server that ships none yields a Browse-only menu (section 9.3.1).
    static func showsNewBlankSubmenu(templates: [BlankHardDisc]) -> Bool {
        !templates.isEmpty
    }
}

/// Naming for a blank hard-disc image the user saves. The save panel is
/// restricted to `.dat` and proposes the template's label; this makes sure the
/// path the panel returns carries the `.dat` extension the server demands, so a
/// name the user typed without one, or with another, does not have the server
/// refuse it.
enum HardDiscImageNaming {
    /// The sole accepted image extension.
    static let datExtension = "dat"

    /// The chosen save URL, made to end in `.dat` (case-insensitive): unchanged
    /// when it already does, otherwise `.dat` is appended.
    static func url(forChosen chosenURL: URL) -> URL {
        if chosenURL.pathExtension.lowercased() == datExtension {
            return chosenURL
        }
        return chosenURL.appendingPathExtension(datExtension)
    }
}
