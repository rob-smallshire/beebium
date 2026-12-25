import { describe, it, expect, vi } from "vitest";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { Disc, Drive, DriveState, DiscErrorKind } from "../src/disc.js";
import { DiscError } from "../src/exceptions.js";

// Proto enum values matching the generated code
const ProtoDiscDriveState = {
    DISC_DRIVE_STATE_EMPTY: 0,
    DISC_DRIVE_STATE_LOADED: 1,
    DISC_DRIVE_STATE_EJECTING: 2,
};

const ProtoDiscErrorKind = {
    DISC_ERROR_KIND_UNSPECIFIED: 0,
    DISC_ERROR_KIND_CANNOT_OPEN: 1,
    DISC_ERROR_KIND_EMPTY: 2,
    DISC_ERROR_KIND_READ_ERROR: 3,
    DISC_ERROR_KIND_UNRECOGNISED: 4,
    DISC_ERROR_KIND_LOAD_FAILED: 5,
    DISC_ERROR_KIND_NO_CONTROLLER: 6,
    DISC_ERROR_KIND_INVALID_DRIVE: 7,
    DISC_ERROR_KIND_DRIVE_OCCUPIED: 8,
    DISC_ERROR_KIND_WRITE_FAILED: 16,
};

function createMockStub(methods: Record<string, (req: any) => any>) {
    const stub: Record<string, any> = {};
    for (const [name, handler] of Object.entries(methods)) {
        stub[name] = vi.fn((request: any, callback: Function) => {
            try {
                const response = handler(request);
                callback(null, response);
            } catch (err) {
                callback(err);
            }
        });
    }
    return stub;
}

function makeDiscStub(overrides?: Record<string, (req: any) => any>) {
    return createMockStub({
        getDriveStatus: () => ({
            hasDiscController: true,
            controllerType: "Acorn1770",
            isSocketed: true,
            installedControllerId: "acorn-1770",
            drives: [
                {
                    drive: 0,
                    state: ProtoDiscDriveState.DISC_DRIVE_STATE_LOADED,
                    discName: "test.ssd",
                    discUrl: "file:///tmp/test.ssd",
                    motorOn: false,
                    currentTrack: 0,
                    writeProtected: false,
                    disc: {
                        name: "test.ssd",
                        sides: 1,
                        format: "SSD",
                        writeProtected: false,
                    },
                },
                {
                    drive: 1,
                    state: ProtoDiscDriveState.DISC_DRIVE_STATE_EMPTY,
                    discName: "",
                    discUrl: "",
                    motorOn: false,
                    currentTrack: 0,
                    writeProtected: false,
                    disc: undefined,
                },
            ],
        }),
        insertDisc: () => ({
            success: true,
            error: "",
            disc: {
                name: "game.ssd",
                sides: 1,
                tracksPerSide: 40,
                sectorsPerTrack: 10,
                sectorSize: 256,
                writeProtected: false,
            },
        }),
        ejectDisc: () => ({ accepted: true, error: "" }),
        cancelEject: () => ({ cancelled: true, error: "" }),
        ...overrides,
    });
}

describe("Disc", () => {
    describe("drive", () => {
        it("drive(0) returns Drive with correct drive number", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            expect(d).toBeInstanceOf(Drive);
            // Verify it queries the correct drive
            const status = await d.getStatus();
            expect(status.drive).toBe(0);
        });

        it("drive(1) returns Drive", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(1);
            expect(d).toBeInstanceOf(Drive);
            const status = await d.getStatus();
            expect(status.drive).toBe(1);
        });
    });

    describe("getStatus", () => {
        it("maps proto drive states correctly", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const status = await disc.getStatus();
            expect(status.hasDiscController).toBe(true);
            expect(status.controllerType).toBe("Acorn1770");
            expect(status.isSocketed).toBe(true);
            expect(status.installedControllerId).toBe("acorn-1770");
            expect(status.drives).toHaveLength(2);
            expect(status.drives[0]!.state).toBe(DriveState.LOADED);
            expect(status.drives[1]!.state).toBe(DriveState.EMPTY);
        });

        it("maps EJECTING state", async () => {
            const stub = makeDiscStub({
                getDriveStatus: () => ({
                    hasDiscController: true,
                    controllerType: "Acorn1770",
                    isSocketed: true,
                    installedControllerId: "acorn-1770",
                    drives: [{
                        drive: 0,
                        state: ProtoDiscDriveState.DISC_DRIVE_STATE_EJECTING,
                        discName: "test.ssd",
                        discUrl: "",
                        motorOn: true,
                        currentTrack: 5,
                        writeProtected: false,
                        disc: undefined,
                    }],
                }),
            });
            const disc = new Disc(stub as any);
            const status = await disc.getStatus();
            expect(status.drives[0]!.state).toBe(DriveState.EJECTING);
        });

        it("maps disc metadata", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const status = await disc.getStatus();
            const d0 = status.drives[0]!;
            expect(d0.disc).toBeDefined();
            expect(d0.disc!.name).toBe("test.ssd");
            expect(d0.disc!.sides).toBe(1);
            expect(d0.disc!.format).toBe("SSD");
            expect(d0.disc!.writeProtected).toBe(false);
        });

        it("maps undefined disc metadata for empty drive", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const status = await disc.getStatus();
            expect(status.drives[1]!.disc).toBeUndefined();
        });
    });

    describe("listBlankDiscs", () => {
        it("maps the templates in the server's order", async () => {
            const stub = makeDiscStub({
                listBlankDiscs: () => ({
                    discs: [
                        { label: "Acorn ADFS L 640K", filename: "Acorn ADFS L 640K.adl",
                          kind: "floppy", sizeBytes: 655360 },
                        { label: "Acorn DFS 80T SS 200K", filename: "Acorn DFS 80T SS 200K.ssd",
                          kind: "floppy", sizeBytes: 204800 },
                    ],
                }),
            });
            const disc = new Disc(stub as any);
            const blankDiscs = await disc.listBlankDiscs();
            expect(blankDiscs.map((d) => d.label)).toEqual([
                "Acorn ADFS L 640K",
                "Acorn DFS 80T SS 200K",
            ]);
            expect(blankDiscs[1]).toEqual({
                label: "Acorn DFS 80T SS 200K",
                filename: "Acorn DFS 80T SS 200K.ssd",
                kind: "floppy",
                sizeBytes: 204800,
            });
        });
    });

    describe("createDisc", () => {
        it("sends the label, destination and overwrite, and returns the created path", async () => {
            const stub = makeDiscStub({
                createDisc: () => ({ success: true, error: "", createdPath: "/tmp/new.ssd", kind: 0 }),
            });
            const disc = new Disc(stub as any);
            const created = await disc.createDisc("Acorn DFS 80T SS 200K", "/tmp/new.ssd", {
                overwrite: true,
            });
            expect(created).toBe("/tmp/new.ssd");
            expect(stub.createDisc!.mock.calls[0]![0]).toEqual({
                label: "Acorn DFS 80T SS 200K",
                destinationPath: "/tmp/new.ssd",
                overwrite: true,
            });
        });

        it("does not overwrite by default", async () => {
            const stub = makeDiscStub({
                createDisc: () => ({ success: true, error: "", createdPath: "/tmp/new.ssd", kind: 0 }),
            });
            const disc = new Disc(stub as any);
            await disc.createDisc("Acorn DFS 80T SS 200K", "/tmp/new.ssd");
            expect(stub.createDisc!.mock.calls[0]![0].overwrite).toBe(false);
        });

        it("throws DiscError classified by the wire kind", async () => {
            const stub = makeDiscStub({
                createDisc: () => ({
                    success: false,
                    error: "destination already exists: /tmp/new.ssd",
                    createdPath: "",
                    kind: 2, // CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS
                }),
            });
            const disc = new Disc(stub as any);
            const error = await disc
                .createDisc("Acorn DFS 80T SS 200K", "/tmp/new.ssd")
                .catch((e: unknown) => e);
            expect(error).toBeInstanceOf(DiscError);
            expect((error as DiscError).kind).toBe(DiscErrorKind.DESTINATION_EXISTS);
            expect((error as DiscError).message).toContain("destination already exists");
        });

        it("classifies a destination with another extension", async () => {
            const stub = makeDiscStub({
                createDisc: () => ({
                    success: false,
                    error: "destination must end in .dsd: /tmp/new.ssd",
                    createdPath: "",
                    kind: 4, // CREATE_DISC_ERROR_KIND_WRONG_EXTENSION
                }),
            });
            const disc = new Disc(stub as any);
            const error = await disc
                .createDisc("Acorn DFS 80T DS 400K", "/tmp/new.ssd")
                .catch((e: unknown) => e);
            expect((error as DiscError).kind).toBe(DiscErrorKind.WRONG_EXTENSION);
        });
    });
});

describe("Drive", () => {
    describe("insert", () => {
        it("converts file path to file:// URL", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.insert("/tmp/game.ssd");
            expect(stub.insertDisc).toHaveBeenCalledWith(
                expect.objectContaining({
                    drive: 0,
                    url: expect.stringMatching(/^file:\/\//),
                    writeProtectOverride: false,
                }),
                expect.any(Function),
            );
            const callArgs = stub.insertDisc.mock.calls[0]![0];
            expect(callArgs.url).toContain("game.ssd");
        });

        it("spells a path as node's file URL, percent-encoded", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.insert("/tmp/my game.ssd");
            const callArgs = stub.insertDisc.mock.calls[0]![0];
            expect(callArgs.url).toBe(pathToFileURL(resolve("/tmp/my game.ssd")).href);
            expect(callArgs.url).toMatch(/^file:\/\/\//);
            expect(callArgs.url).toContain("my%20game.ssd");
        });

        it.runIf(process.platform === "win32")(
            "spells a Windows drive path file:///C:/...",
            async () => {
                const stub = makeDiscStub();
                const disc = new Disc(stub as any);
                const d = disc.drive(0);
                await d.insert("C:\\discs\\game.ssd");
                const callArgs = stub.insertDisc.mock.calls[0]![0];
                expect(callArgs.url).toBe("file:///C:/discs/game.ssd");
            },
        );

        it("passes URL as-is when it has a scheme", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.insert("file:///absolute/path/game.ssd");
            expect(stub.insertDisc).toHaveBeenCalledWith(
                expect.objectContaining({
                    url: "file:///absolute/path/game.ssd",
                }),
                expect.any(Function),
            );
        });

        it("passes http URL as-is", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.insert("http://example.com/game.ssd");
            expect(stub.insertDisc).toHaveBeenCalledWith(
                expect.objectContaining({
                    url: "http://example.com/game.ssd",
                }),
                expect.any(Function),
            );
        });

        it("returns disc metadata on success", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            const meta = await d.insert("/tmp/game.ssd");
            expect(meta.name).toBe("game.ssd");
            expect(meta.sides).toBe(1);
        });

        it("throws DiscError on failure", async () => {
            const stub = makeDiscStub({
                insertDisc: () => ({ success: false, error: "bad format", disc: undefined }),
            });
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await expect(d.insert("/tmp/bad.img")).rejects.toThrow(DiscError);
            await expect(d.insert("/tmp/bad.img")).rejects.toThrow("Insert failed on drive 0: bad format");
        });

        it("passes writeProtect flag", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(1);
            await d.insert("/tmp/game.ssd", true);
            expect(stub.insertDisc).toHaveBeenCalledWith(
                expect.objectContaining({
                    drive: 1,
                    writeProtectOverride: true,
                }),
                expect.any(Function),
            );
        });
    });

    describe("cancelEject", () => {
        it("asks the server to abandon a pending eject", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            await disc.drive(1).cancelEject();
            expect(stub.cancelEject).toHaveBeenCalledWith(
                { drive: 1 },
                expect.any(Function),
            );
        });

        it("throws when there was nothing to cancel", async () => {
            const stub = makeDiscStub({
                cancelEject: () => ({ cancelled: false, error: "No eject pending" }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).cancelEject()).rejects.toThrow(/No eject pending/);
        });
    });

    describe("eject", () => {
        it("sends correct eject options", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.eject({ immediate: true, quiescenceMs: 500 });
            expect(stub.ejectDisc).toHaveBeenCalledWith(
                {
                    drive: 0,
                    immediate: true,
                    quiescenceMs: 500,
                },
                expect.any(Function),
            );
        });

        it("uses defaults when no options", async () => {
            const stub = makeDiscStub();
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await d.eject();
            expect(stub.ejectDisc).toHaveBeenCalledWith(
                {
                    drive: 0,
                    immediate: false,
                    quiescenceMs: 0,
                },
                expect.any(Function),
            );
        });

        it("throws DiscError when eject not accepted", async () => {
            const stub = makeDiscStub({
                ejectDisc: () => ({ accepted: false, error: "drive empty" }),
            });
            const disc = new Disc(stub as any);
            const d = disc.drive(0);
            await expect(d.eject()).rejects.toThrow(DiscError);
        });

        it("says what a forced eject did not save", async () => {
            const stub = makeDiscStub({
                ejectDisc: () => ({ accepted: true, error: "", writeFailure: "Not saved." }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).eject({ immediate: true })).resolves.toEqual({ writeFailure: "Not saved." });
        });

        it("classifies a refusal to lose changes", async () => {
            const stub = makeDiscStub({
                ejectDisc: () => ({
                    accepted: false,
                    error: "Held in memory.",
                    kind: ProtoDiscErrorKind.DISC_ERROR_KIND_WRITE_FAILED,
                }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).eject()).rejects.toMatchObject({
                message: expect.stringContaining("Held in memory."),
                kind: DiscErrorKind.WRITE_FAILED,
            });
        });

        it("stops waiting for an eject the server cancelled to keep changes", async () => {
            const stub = makeDiscStub({
                getDriveStatus: () => ({
                    drives: [
                        {
                            drive: 0,
                            state: ProtoDiscDriveState.DISC_DRIVE_STATE_LOADED,
                            writeFailure: "Held in memory.",
                        },
                    ],
                }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).waitForEject()).rejects.toThrow("Held in memory.");
        });
    });

    describe("error classification", () => {
        it("maps the wire kind onto DiscError.kind for a failed insert", async () => {
            const stub = makeDiscStub({
                insertDisc: () => ({
                    success: false,
                    error: "Unrecognised disc image format (size=3000, ext=.ssd): x",
                    kind: ProtoDiscErrorKind.DISC_ERROR_KIND_UNRECOGNISED,
                }),
            });
            const disc = new Disc(stub as any);
            try {
                await disc.drive(0).insert("/tmp/x.ssd");
                expect.unreachable("insert should have thrown");
            } catch (err) {
                expect(err).toBeInstanceOf(DiscError);
                expect((err as DiscError).kind).toBe(DiscErrorKind.UNRECOGNISED);
            }
        });

        it("maps an occupied drive on insert", async () => {
            const stub = makeDiscStub({
                insertDisc: () => ({
                    success: false,
                    error: "Drive 0 already holds a disc; eject it first",
                    kind: ProtoDiscErrorKind.DISC_ERROR_KIND_DRIVE_OCCUPIED,
                }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).insert("/tmp/x.ssd")).rejects.toMatchObject({
                kind: DiscErrorKind.DRIVE_OCCUPIED,
            });
        });

        it("classifies an unset wire kind as UNSPECIFIED", async () => {
            const stub = makeDiscStub({
                insertDisc: () => ({ success: false, error: "some failure" }),
            });
            const disc = new Disc(stub as any);
            await expect(disc.drive(0).insert("/tmp/x.ssd")).rejects.toMatchObject({
                kind: DiscErrorKind.UNSPECIFIED,
            });
        });
    });
});
