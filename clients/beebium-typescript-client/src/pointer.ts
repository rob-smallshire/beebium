/**
 * Pointing devices: the mouse or tracker ball in the machine's user port, for
 * the Beebium TypeScript client.
 *
 * A pointing device reports motion, not position. The server keeps the
 * guest's pointer under the host's: this module sends it the host pointer's
 * events and reads back where it thinks the guest's pointer is. It wraps
 * PointerService.
 */

import type { ClientWritableStream, ServiceError } from "@grpc/grpc-js";
import { promisify } from "./call-utils.js";
import {
    PointerObserver as ProtoPointerObserver,
    type ListPointersRequest,
    type ListPointersResponse,
    type PointerEvent,
    type PointerServiceClient,
    type PointerStatus as ProtoPointerStatus,
} from "./generated/pointer.js";
import { toAsyncIterable } from "./stream-utils.js";

/** How the server knows where the guest's pointer is. */
export type PointerObserver = "none" | "memory" | "sprite";

/** A pointing device attached to the machine, its buttons left to right. */
export interface PointerDevice {
    pointerId: string;
    displayName: string;
    buttons: { id: string; displayName: string }[];
}

/** What the server knows of the guest's pointer. */
export interface PointerStatus {
    pointerId: string;
    observer: PointerObserver;
    /** Where the guest's pointer is thought to be, in frame pixels. */
    guestPosition?: { x: number; y: number };
    converged: boolean;
    constrained: boolean;
    /** The counts the device has yet to pass to the guest. */
    owed: { x: number; y: number };
    /** The sequence number of the last event the server applied. */
    lastSequence: number;
}

function toObserver(observer: ProtoPointerObserver): PointerObserver {
    switch (observer) {
        case ProtoPointerObserver.POINTER_OBSERVER_MEMORY:
            return "memory";
        case ProtoPointerObserver.POINTER_OBSERVER_SPRITE:
            return "sprite";
        default:
            return "none";
    }
}

function toStatus(status: ProtoPointerStatus): PointerStatus {
    return {
        pointerId: status.pointerId,
        observer: toObserver(status.observer),
        guestPosition: status.guestPosition && { x: status.guestPosition.x, y: status.guestPosition.y },
        converged: status.converged,
        constrained: status.constrained,
        owed: { x: status.owedX, y: status.owedY },
        lastSequence: Number(status.lastSequence),
    };
}

/**
 * Client for PointerService.
 *
 * The events go down one stream, opened by the first of them and ended by
 * `release()`; its end releases every button. Each call resolves with the
 * event's sequence number without waiting for the server: `lastSequence` in
 * the status tells when it has been applied. An event the server refuses ends
 * the stream, and the next call, or `release()`, rejects with the error.
 *
 * @example
 *     await bbc.pointer.moveTo(100, 100); // the host pointer arrives here
 *     await bbc.pointer.moveTo(150, 80);  // and the guest's follows it
 *     await bbc.pointer.buttons({ execute: true });
 *     await bbc.pointer.release();
 */
export class Pointer {
    private readonly _stub: PointerServiceClient;
    private _pointerId?: string;
    private _buttons: Record<string, boolean> = {};
    private _sequence = 0;
    private _stream?: {
        call: ClientWritableStream<PointerEvent>;
        ended: Promise<ServiceError | null>;
        done: boolean;
    };

    constructor(stub: PointerServiceClient) {
        this._stub = stub;
    }

    /** The pointing devices attached to the machine; empty when there are none. */
    async list(): Promise<PointerDevice[]> {
        const response = await promisify<ListPointersRequest, ListPointersResponse>(
            this._stub as unknown as Record<string, Function>,
            "listPointers",
            {},
        );
        return response.pointers.map((pointer) => ({
            pointerId: pointer.pointerId,
            displayName: pointer.displayName,
            buttons: pointer.buttons.map(({ id, displayName }) => ({ id, displayName })),
        }));
    }

    /** Send the events to this device rather than to the first attached. */
    select(pointerId: string): void {
        this._pointerId = pointerId;
    }

    /**
     * The host pointer is at this position, in frame pixels. The first
     * position after a stream opens, or after `leaveDisplay()`, is where the
     * two pointers are taken to meet, and moves nothing.
     */
    async moveTo(x: number, y: number): Promise<number> {
        return this.send({ position: { x, y } });
    }

    /**
     * The host pointer moved by this many points, right and down, over a view
     * of this size.
     */
    async motion(dx: number, dy: number, viewWidth: number, viewHeight: number): Promise<number> {
        return this.send({
            motion: {
                dxPoints: dx,
                dyPoints: dy,
                viewWidthPoints: viewWidth,
                viewHeightPoints: viewHeight,
            },
        });
    }

    /** The host pointer went off the display. */
    async leaveDisplay(): Promise<number> {
        return this.send({ leftDisplay: true });
    }

    /** Press or release buttons by id; the others stay as they are. */
    async buttons(pressed: Record<string, boolean>): Promise<number> {
        this._buttons = { ...this._buttons, ...pressed };
        return this.send({});
    }

    /**
     * End the stream, which releases every button, and wait for the server to
     * have applied it all.
     */
    async release(): Promise<void> {
        this._buttons = {};
        const stream = this._stream;
        this._stream = undefined;
        if (!stream) return;
        if (!stream.done) stream.call.end();
        const error = await stream.ended;
        if (error) throw error;
    }

    /** What the server knows of the guest's pointer now. */
    async status(): Promise<PointerStatus> {
        for await (const status of this.watchStatus()) {
            return status;
        }
        throw new Error("The server ended the pointer status stream.");
    }

    /** The status now, and again whenever it changes. */
    async *watchStatus(): AsyncGenerator<PointerStatus> {
        const pointerId = await this.pointerId();
        const stream = this._stub.watchPointerStatus({ pointerId });
        for await (const status of toAsyncIterable<ProtoPointerStatus>(stream)) {
            yield toStatus(status);
        }
    }

    private async pointerId(): Promise<string> {
        if (this._pointerId === undefined) {
            const [first] = await this.list();
            if (!first) throw new Error("No pointing device is attached to this machine.");
            this._pointerId = first.pointerId;
        }
        return this._pointerId;
    }

    private async send(
        input: Pick<PointerEvent, "position" | "motion" | "leftDisplay">,
    ): Promise<number> {
        const buttons = Object.entries(this._buttons).map(([id, pressed]) => ({ id, pressed }));
        const pointerId = await this.pointerId();
        if (this._stream?.done) await this.release(); // rejects with what ended it
        if (!this._stream) this._stream = this.open();
        const sequence = ++this._sequence;
        this._stream.call.write({ pointerId, sequence, buttons, ...input });
        return sequence;
    }

    private open(): NonNullable<Pointer["_stream"]> {
        let finish: (error: ServiceError | null) => void;
        const ended = new Promise<ServiceError | null>((resolve) => {
            finish = resolve;
        });
        const call = this._stub.streamPointer((error) => {
            stream.done = true;
            finish(error);
        });
        const stream = { call, ended, done: false };
        return stream;
    }
}
