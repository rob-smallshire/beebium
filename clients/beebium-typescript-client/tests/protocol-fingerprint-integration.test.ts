/**
 * Protocol fingerprint handshake test.
 *
 * Beebium.launch / Beebium.connect verify the server's protocol fingerprint
 * against the client's compiled-in PROTOCOL_FINGERPRINT and reject a mismatch.
 * Here we confirm a matched server connects and reports the same fingerprint.
 */

import { execFileSync } from "node:child_process";
import { realpathSync } from "node:fs";
import { dirname, join } from "node:path";
import { describe, it, expect, afterEach } from "vitest";
import { Beebium, PROTOCOL_FINGERPRINT } from "../src/index.js";

describe("protocol fingerprint", () => {
    let bbc: Beebium | undefined;

    afterEach(async () => {
        await bbc?.close();
        bbc = undefined;
    });

    it("a matched server connects and reports the client's fingerprint", async () => {
        // launch() succeeding already means the handshake passed; assert the
        // reported value too.
        bbc = await Beebium.launch({ model: "B" });
        expect(await bbc.system.getProtocolFingerprint()).toBe(PROTOCOL_FINGERPRINT);
    });

    it("the server reports the version and build it prints for --version", async () => {
        bbc = await Beebium.launch({ model: "B" });
        // The model names are links to beebium-server, or on Windows sit beside it.
        const invoked = realpathSync(await bbc.system.getExecutablePath());
        const server = join(
            dirname(invoked),
            process.platform === "win32" ? "beebium-server.exe" : "beebium-server",
        );
        const printed = execFileSync(server, ["--version"], { encoding: "utf8" });
        const version = await bbc.system.getServerVersion();
        const buildId = await bbc.system.getBuildId();
        expect(version).not.toBe("");
        expect(buildId).not.toBe("");
        expect(printed.trimEnd()).toBe(`beebium-server ${version} (${buildId})`);
    });
});
