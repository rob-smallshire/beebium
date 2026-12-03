import { describe, it, expect, vi } from "vitest";
import { Pointer } from "../src/pointer.js";

const DEVICE = {
    pointerId: "amx-mouse",
    displayName: "AMX Mouse",
    buttons: [{ id: "execute", displayName: "Execute" }],
};

/** A stub whose event stream finishes cleanly when ended. */
function createMockStub(pointers: unknown[] = [DEVICE]) {
    const written: any[] = [];
    const callbacks: Function[] = [];
    const stub = {
        listPointers: vi.fn((_request: any, callback: Function) => callback(null, { pointers })),
        streamPointer: vi.fn((callback: Function) => {
            callbacks.push(callback);
            return {
                write: (event: any) => written.push(event),
                end: () => callback(null, { events: written.length }),
            };
        }),
    };
    return { stub, written, callbacks };
}

describe("Pointer", () => {
    it("lists the pointing devices", async () => {
        const { stub } = createMockStub();
        expect(await new Pointer(stub as any).list()).toEqual([DEVICE]);
    });

    it("sends events down one stream, with the buttons held", async () => {
        const { stub, written } = createMockStub();
        const pointer = new Pointer(stub as any);
        expect(await pointer.moveTo(100, 50)).toBe(1);
        await pointer.buttons({ execute: true });
        await pointer.motion(3, -4, 640, 512);
        await pointer.leaveDisplay();
        await pointer.release();

        const held = [{ id: "execute", pressed: true }];
        expect(stub.streamPointer).toHaveBeenCalledTimes(1);
        expect(written).toEqual([
            { pointerId: "amx-mouse", sequence: 1, buttons: [], position: { x: 100, y: 50 } },
            { pointerId: "amx-mouse", sequence: 2, buttons: held },
            {
                pointerId: "amx-mouse",
                sequence: 3,
                buttons: held,
                motion: { dxPoints: 3, dyPoints: -4, viewWidthPoints: 640, viewHeightPoints: 512 },
            },
            { pointerId: "amx-mouse", sequence: 4, buttons: held, leftDisplay: true },
        ]);
    });

    it("rejects the next call with what ended the stream, then starts afresh", async () => {
        const { stub, callbacks } = createMockStub();
        const pointer = new Pointer(stub as any);
        await pointer.buttons({ left: true });
        callbacks[0](new Error("no button named left"));
        await expect(pointer.moveTo(1, 1)).rejects.toThrow("no button named left");
        await pointer.moveTo(1, 1);
        expect(stub.streamPointer).toHaveBeenCalledTimes(2);
    });

    it("refuses to send with nothing attached", async () => {
        const { stub } = createMockStub([]);
        await expect(new Pointer(stub as any).moveTo(1, 1)).rejects.toThrow("No pointing device");
    });
});
