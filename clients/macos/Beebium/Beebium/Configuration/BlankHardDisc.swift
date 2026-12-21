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

/// A failure creating a blank hard disc: its class (from the CLI's exit code)
/// and the server's own words, which the row shows after our own sentence. The
/// class is `Beebium_CreateDiscErrorKind`, the same enum the floppy and tape
/// creation paths use, so the marker and sentence lead read identically (and a
/// connection-holding client, which gets the enum straight from the RPC, agrees
/// with this CLI path).
struct HardDiscCreateError: Error, Equatable {
    let kind: Beebium_CreateDiscErrorKind
    /// The server's message (its stderr, with any leading "Error: " removed),
    /// shown after our sentence as SaveClient.sentence joins them.
    let serverMessage: String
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

    /// Classify a `create-hard-disc` outcome. On success (exit 0) the created
    /// `.dat` path is on stdout; on failure the exit code is the CLI's contract
    /// (not its message, which is user-facing text and may be reworded), so the
    /// class is read from the code and the server's sentence is carried for
    /// display beneath our own. The same codes the Linux client keys on, so the
    /// two clients agree.
    /// - Returns: the created `.dat` path, or a classified error.
    static func createResult(stdout: String, stderr: String, exitCode: Int32?)
        -> Result<String, HardDiscCreateError> {
        if exitCode == 0 {
            let path = stdout.trimmingCharacters(in: .whitespacesAndNewlines)
            if !path.isEmpty {
                return .success(path)
            }
            // Exit 0 but no path is an anomaly we cannot name; treat as a write
            // failure so the row still reports honestly.
            return .failure(HardDiscCreateError(kind: .writeFailed, serverMessage: ""))
        }
        return .failure(HardDiscCreateError(
            kind: classify(exitCode: exitCode),
            serverMessage: strippingErrorPrefix(stderr)))
    }

    /// Drop a leading "Error: " the CLI prints, so our sentence is completed by
    /// the server's words alone.
    static func strippingErrorPrefix(_ text: String) -> String {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        let prefix = "Error: "
        return trimmed.hasPrefix(prefix) ? String(trimmed.dropFirst(prefix.count)) : trimmed
    }

    /// Map a `create-hard-disc` exit code to its error class. The codes are the
    /// CLI's contract: 64 wrong extension, 66 unknown label, 73 destination
    /// exists, 74 write failed. A spawn failure (nil) or any other code is
    /// unspecified, so the row falls back to its generic marker and sentence.
    static func classify(exitCode: Int32?) -> Beebium_CreateDiscErrorKind {
        switch exitCode {
        case 64: return .wrongExtension
        case 66: return .unknownLabel
        case 73: return .destinationExists
        case 74: return .writeFailed
        default: return .unspecified
        }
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
