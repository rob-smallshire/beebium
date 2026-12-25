/**
 * System service interface for the Beebium TypeScript client.
 *
 * Provides machine identity, status monitoring, shutdown control,
 * and service advertisement management.
 */

import { Metadata, status as grpcStatus } from "@grpc/grpc-js";
import { BeebiumError } from "./exceptions.js";
import type { SystemServiceClient } from "./generated/system.js";
import type {
    SystemInfo,
    ServerStatusEvent as ProtoServerStatusEvent,
    MachineIdentity as ProtoMachineIdentity,
    DescriptionPlaceholder as ProtoDescriptionPlaceholder,
    SetMachineNameResponse as ProtoSetMachineNameResponse,
    SetMachineDescriptionResponse as ProtoSetMachineDescriptionResponse,
    ListDescriptionPlaceholdersResponse as ProtoListDescriptionPlaceholdersResponse,
    PreviewMachineDescriptionResponse as ProtoPreviewMachineDescriptionResponse,
    LaunchProvenance as ProtoLaunchProvenance,
    ShutdownConditionStatus as ProtoShutdownConditionStatus,
    AdvertisementState as ProtoAdvertisementState,
    PacingStats as ProtoPacingStats,
} from "./generated/system.js";
import {
    ServerStatusType,
    ShutdownMode as ProtoShutdownMode,
} from "./generated/system.js";
import { promisify, promisifyWithMetadata } from "./call-utils.js";
import { toAsyncIterable } from "./stream-utils.js";

export enum ServerStatus {
    READY = "ready",
    SHUTTING_DOWN = "shutting_down",
    IDENTITY_CHANGED = "identity_changed",
    SHUTDOWN_PROGRESS = "shutdown_progress",
    /**
     * Periodic liveness tick, emitted on an otherwise-idle stream every few
     * seconds. Its absence (no events within a timeout) signals a
     * silently-unreachable server -- a network partition or a frozen process.
     */
    HEARTBEAT = "heartbeat",
}

export enum ShutdownMode {
    GRACEFUL = "graceful",
    IMMEDIATE = "immediate",
}

export interface Provenance {
    type: string;
    instanceUuid: string;
    version: string;
    timestamp: number;
}

export interface MachineIdentity {
    uuid: string;
    /**
     * The machine's name, plain text and never a template: what titles and
     * the network announcement show. A saved machine's is its document's
     * name; a machine not yet saved can be renamed with `setMachineName`.
     * A change arrives as an IDENTITY_CHANGED status event.
     */
    name: string;
    /**
     * The machine's description, shown beside its name: `descriptionTemplate`
     * rendered against the current values of its placeholders, re-rendered
     * about once a second. Empty when there is no template.
     */
    description: string;
    /**
     * The description as the user edits it: ordinary text in which `{key}`
     * stands for a placeholder's current value, e.g.
     * "Station {econet-station} (AUN)"; empty for none. See
     * docs/discussion/machine-name-templates.md.
     */
    descriptionTemplate: string;
    modelType: string;
    modelName: string;
}

/**
 * A placeholder a machine description template can use, and its value on
 * this machine. The server owns the set: a client lists it rather than
 * knowing any keys itself.
 */
export interface DescriptionPlaceholder {
    /** Used in templates as `{key}`, e.g. "econet-station". */
    key: string;
    /** Short human name for a picker: "Econet station". */
    label: string;
    /** One sentence on what it shows and when it changes. */
    description: string;
    /** Picker heading: "Machine", "Econet". */
    group: string;
    /**
     * The text to insert into a template for this placeholder
     * ("{econet-station}"). Insert this rather than building it from `key`.
     */
    insertion: string;
    /** The current value on this machine, as text; empty when not applicable. */
    value: string;
    /**
     * False when this machine cannot have a value (an Econet placeholder
     * with no Econet fitted); the placeholder then renders as empty.
     */
    applicable: boolean;
}

/**
 * What a rendering could not substitute, so a caller can warn without
 * parsing the template itself.
 */
export interface DescriptionTemplateReport {
    /**
     * The inner text of each `{...}` that is not a known key (rendered
     * verbatim), once each, in order; "" for an empty `{}`.
     */
    unknownKeys: string[];
    /** Known keys that do not apply to this machine (rendered empty). */
    inapplicableKeys: string[];
    /** Malformed fragments, rendered literally: an unterminated "{..." or a lone "}". */
    malformed: string[];
}

/** The rendering of a description template, without anything changing. */
export interface MachineDescriptionPreview {
    /** The description as `MachineIdentity.description` would be with this template. */
    description: string;
    /** What the rendering could not substitute. */
    report: DescriptionTemplateReport;
}

/** The outcome of setting a machine's description template. */
export interface SetMachineDescriptionResult {
    /** The updated identity: the template and its rendering. */
    identity: MachineIdentity;
    /** What the rendering could not substitute. */
    report: DescriptionTemplateReport;
}

export interface ShutdownResponse {
    accepted: boolean;
    message: string;
}

export interface ShutdownConditionStatus {
    name: string;
    ready: boolean;
    elapsedMs: number;
    timeoutMs: number;
}

export interface AdvertisementState {
    enabled: boolean;
    available: boolean;
    advertisedName: string;
}

export interface ServerStatusEvent {
    status: ServerStatus;
    message: string;
    shutdownGraceMs: number;
    identity?: MachineIdentity;
    shutdownConditions: ShutdownConditionStatus[];
}

/**
 * Snapshot of emulation pacing and speed headroom.
 *
 * The speed fields are sampled by the server over its pacing window (~5s),
 * so they update slowly and steadily -- intended for a polled readout
 * (e.g. a UI speed slider once per second), not a high-frequency series.
 */
export interface PacingStats {
    /** Total pacing ticks since start. */
    ticksExecuted: number;
    /** Ticks where sleep was cut short for I/O. */
    ticksIoSkipped: number;
    /** Current drift in cycles (+ = ahead of real time). */
    controllerDrift: number;
    /** Accumulated drift (time debt). */
    controllerIntegral: number;
    /** Configured multiplier (0.0 = unlimited). */
    speedMultiplier: number;
    /** Actual emulated rate / base clock over the window. */
    achievedSpeedMultiplier: number;
    /** Estimated ceiling at current host load; 0.0 = no estimate yet. */
    estimatedMaxSpeedMultiplier: number;
}

function mapServerStatus(protoStatus: ServerStatusType): ServerStatus {
    switch (protoStatus) {
        case ServerStatusType.SERVER_STATUS_READY:
            return ServerStatus.READY;
        case ServerStatusType.SERVER_STATUS_SHUTTING_DOWN:
            return ServerStatus.SHUTTING_DOWN;
        case ServerStatusType.SERVER_STATUS_IDENTITY_CHANGED:
            return ServerStatus.IDENTITY_CHANGED;
        case ServerStatusType.SERVER_STATUS_HEARTBEAT:
            return ServerStatus.HEARTBEAT;
        case ServerStatusType.SERVER_STATUS_SHUTDOWN_PROGRESS:
            return ServerStatus.SHUTDOWN_PROGRESS;
        default:
            return ServerStatus.READY;
    }
}

function mapShutdownMode(mode: ShutdownMode): ProtoShutdownMode {
    switch (mode) {
        case ShutdownMode.GRACEFUL:
            return ProtoShutdownMode.SHUTDOWN_GRACEFUL;
        case ShutdownMode.IMMEDIATE:
            return ProtoShutdownMode.SHUTDOWN_IMMEDIATE;
    }
}

function toMachineIdentity(proto: ProtoMachineIdentity): MachineIdentity {
    return {
        uuid: proto.uuid,
        name: proto.name,
        description: proto.description,
        descriptionTemplate: proto.descriptionTemplate,
        modelType: proto.modelType,
        modelName: proto.modelName,
    };
}

function toDescriptionPlaceholder(proto: ProtoDescriptionPlaceholder): DescriptionPlaceholder {
    return {
        key: proto.key,
        label: proto.label,
        description: proto.description,
        group: proto.group,
        insertion: proto.insertion,
        value: proto.value,
        applicable: proto.applicable,
    };
}

function toDescriptionTemplateReport(
    proto: DescriptionTemplateReport | undefined,
): DescriptionTemplateReport {
    return {
        unknownKeys: [...(proto?.unknownKeys ?? [])],
        inapplicableKeys: [...(proto?.inapplicableKeys ?? [])],
        malformed: [...(proto?.malformed ?? [])],
    };
}

function toProvenance(proto: ProtoLaunchProvenance): Provenance {
    return {
        type: proto.type,
        instanceUuid: proto.instanceUuid,
        version: proto.version,
        timestamp: proto.timestamp,
    };
}

function toShutdownConditionStatus(proto: ProtoShutdownConditionStatus): ShutdownConditionStatus {
    return {
        name: proto.name,
        ready: proto.ready,
        elapsedMs: proto.elapsedMs,
        timeoutMs: proto.timeoutMs,
    };
}

function toAdvertisementState(proto: ProtoAdvertisementState): AdvertisementState {
    return {
        enabled: proto.enabled,
        available: proto.available,
        advertisedName: proto.advertisedName,
    };
}

function toServerStatusEvent(proto: ProtoServerStatusEvent): ServerStatusEvent {
    return {
        status: mapServerStatus(proto.status),
        message: proto.message,
        shutdownGraceMs: proto.shutdownGraceMs,
        identity: proto.identity ? toMachineIdentity(proto.identity) : undefined,
        shutdownConditions: proto.shutdownConditions.map(toShutdownConditionStatus),
    };
}

/**
 * System service interface.
 *
 * Provides machine identity, status monitoring, shutdown control,
 * and service advertisement management.
 */
export class System {
    private readonly stub: SystemServiceClient;
    private readonly instanceUuid: string | undefined;

    constructor(stub: SystemServiceClient, instanceUuid?: string) {
        this.stub = stub;
        this.instanceUuid = instanceUuid;
    }

    /** Get the system info from the server. */
    private async getSystemInfo(): Promise<SystemInfo> {
        return promisify<{}, SystemInfo>(
            this.stub as unknown as Record<string, Function>,
            "getSystemInfo",
            {},
        );
    }

    /** Get the machine identity. */
    async getIdentity(): Promise<MachineIdentity> {
        const info = await this.getSystemInfo();
        if (!info.identity) {
            throw new Error("Server returned no identity");
        }
        return toMachineIdentity(info.identity);
    }

    /** Get the launch provenance. */
    async getProvenance(): Promise<Provenance> {
        const info = await this.getSystemInfo();
        if (!info.provenance) {
            throw new Error("Server returned no provenance");
        }
        return toProvenance(info.provenance);
    }

    /**
     * Rename the machine. A name is plain text, never a template, and must
     * not be empty. A saved machine is named by its document, so its
     * document is renamed: its directory moves to `<name>.beebium-machine`
     * beside it while it runs. A name that cannot name a file on every host
     * is refused with INVALID_ARGUMENT, one whose directory exists with
     * ALREADY_EXISTS.
     */
    async setMachineName(name: string): Promise<MachineIdentity> {
        const response = await promisify<{ name: string }, ProtoSetMachineNameResponse>(
            this.stub as unknown as Record<string, Function>,
            "setMachineName",
            { name },
        );
        if (!response.identity) {
            throw new Error("Server returned no identity after setMachineName");
        }
        return toMachineIdentity(response.identity);
    }

    /**
     * Set the machine's description template (empty for none). Returns the
     * updated identity (template and rendering) and what the rendering could
     * not substitute. Unknown keys do not make it fail: they render verbatim,
     * braces included.
     */
    async setMachineDescription(descriptionTemplate: string): Promise<SetMachineDescriptionResult> {
        const response = await promisify<
            { descriptionTemplate: string },
            ProtoSetMachineDescriptionResponse
        >(this.stub as unknown as Record<string, Function>, "setMachineDescription", {
            descriptionTemplate,
        });
        if (!response.identity) {
            throw new Error("Server returned no identity after setMachineDescription");
        }
        return {
            identity: toMachineIdentity(response.identity),
            report: toDescriptionTemplateReport(response.report),
        };
    }

    /**
     * List the placeholders a description template can use on this server,
     * with their current values on this machine, in a stable order.
     */
    async listDescriptionPlaceholders(): Promise<DescriptionPlaceholder[]> {
        const response = await promisify<{}, ProtoListDescriptionPlaceholdersResponse>(
            this.stub as unknown as Record<string, Function>,
            "listDescriptionPlaceholders",
            {},
        );
        return response.placeholders.map(toDescriptionPlaceholder);
    }

    /**
     * Render `descriptionTemplate` against this machine without changing
     * anything, for a live preview while the user edits a description.
     */
    async previewMachineDescription(descriptionTemplate: string): Promise<MachineDescriptionPreview> {
        const response = await promisify<
            { descriptionTemplate: string },
            ProtoPreviewMachineDescriptionResponse
        >(this.stub as unknown as Record<string, Function>, "previewMachineDescription", {
            descriptionTemplate,
        });
        return {
            description: response.description,
            report: toDescriptionTemplateReport(response.report),
        };
    }

    /** Subscribe to server status events as an async iterable. */
    async *watchStatus(): AsyncIterable<ServerStatusEvent> {
        const stream = this.stub.watchServerStatus({});
        for await (const event of toAsyncIterable(stream)) {
            yield toServerStatusEvent(event);
        }
    }

    /**
     * Wait for the server to report READY status.
     *
     * Returns true if a READY event was received within the timeout,
     * false if the timeout elapsed.
     */
    async waitForReady(timeoutMs: number = 5000): Promise<boolean> {
        return new Promise<boolean>(async (resolve) => {
            const timer = setTimeout(() => {
                resolve(false);
            }, timeoutMs);

            try {
                for await (const event of this.watchStatus()) {
                    if (event.status === ServerStatus.READY) {
                        clearTimeout(timer);
                        resolve(true);
                        return;
                    }
                }
                // Stream ended without a READY event.
                clearTimeout(timer);
                resolve(false);
            } catch {
                clearTimeout(timer);
                resolve(false);
            }
        });
    }

    /** Get the nominal CPU clock speed in Hz. */
    async getClockSpeedHz(): Promise<number> {
        const info = await this.getSystemInfo();
        return info.clockSpeedHz;
    }

    /**
     * Get the wire-protocol fingerprint the server was built against.
     * Empty if the server predates protocol fingerprinting.
     */
    async getProtocolFingerprint(): Promise<string> {
        const info = await this.getSystemInfo();
        return info.protocolFingerprint;
    }

    /**
     * The server's own version, as `beebium-server --version` prints it, e.g.
     * "0.29.0". Empty if the server does not know it.
     */
    async getServerVersion(): Promise<string> {
        const info = await this.getSystemInfo();
        return info.serverVersion;
    }

    /**
     * Which build of the code the server is, e.g. "d0f1d9bf, 2026-12-05".
     *
     * The abbreviated git commit, with `-dirty` when the tree had uncommitted
     * changes, and the build date: what `beebium-server --version` prints in
     * parentheses. The commit is `unknown` for a build outside a git checkout.
     * Quote it in a bug report; do not parse it.
     *
     * Empty if the server does not know it.
     */
    async getBuildId(): Promise<string> {
        const info = await this.getSystemInfo();
        return info.buildId;
    }

    /**
     * Filesystem path of the running server executable.
     *
     * Resolved by the server from the OS rather than argv[0], so a server
     * started through a PATH symlink reports its real target. Use this to
     * identify which binary a connection actually reached -- notably when
     * diagnosing a protocol fingerprint mismatch.
     *
     * Empty if the server cannot determine its own path.
     */
    async getExecutablePath(): Promise<string> {
        const info = await this.getSystemInfo();
        return info.executablePath;
    }

    /**
     * An opaque token identifying the host the server is running on.
     *
     * Compare it with a token derived the same way on this host to learn
     * whether the two processes share a filesystem -- which is what any
     * exchange of paths depends on. `Drive.insert` sends a path for the
     * server to open, and a drive's `discUrl` is a path on the server, so
     * both are meaningless across hosts.
     *
     * Network addresses cannot answer this: a client may reach a server on
     * its own machine over loopback, over that machine's LAN address, or
     * through a Bonjour ".local" name that resolves back to itself.
     *
     * The token is `sha256("beebium-host-v1:" + hostIdentifier)` in
     * lowercase hex, where the host identifier is `gethostuuid()` on macOS,
     * `/etc/machine-id` on Linux and the `MachineGuid` registry value on
     * Windows. Deriving this host's own is left to the caller: Node reaches
     * none of those directly on every platform, and an automation script is
     * usually running alongside its server anyway. See
     * docs/frontend-local-server-gating.md.
     *
     * Empty if the server's host will not identify itself, which must be
     * read as "unknown" rather than as matching another empty value.
     */
    async getHostFingerprint(): Promise<string> {
        const info = await this.getSystemInfo();
        return info.hostFingerprint;
    }

    /** Get the number of connected clients. */
    async getClientCount(): Promise<number> {
        const info = await this.getSystemInfo();
        return info.connections?.clientCount ?? 0;
    }

    /**
     * Request the server to shut down.
     *
     * Sends the instance UUID as metadata if it was provided at construction.
     */
    async requestShutdown(
        mode: ShutdownMode = ShutdownMode.GRACEFUL,
        gracePeriodMs: number = 5000,
    ): Promise<ShutdownResponse> {
        const request = {
            mode: mapShutdownMode(mode),
            gracePeriodMs,
        };

        let response: { accepted: boolean; message: string };

        if (this.instanceUuid) {
            const metadata = new Metadata();
            metadata.set("x-beebium-instance-uuid", this.instanceUuid);
            response = await promisifyWithMetadata<typeof request, { accepted: boolean; message: string }>(
                this.stub as unknown as Record<string, Function>,
                "requestShutdown",
                request,
                metadata,
            );
        } else {
            response = await promisify<typeof request, { accepted: boolean; message: string }>(
                this.stub as unknown as Record<string, Function>,
                "requestShutdown",
                request,
            );
        }

        return {
            accepted: response.accepted,
            message: response.message,
        };
    }

    /**
     * Let the server outlive the client that launched it.
     *
     * The server stops exiting with its launcher (if it was launched with
     * --exit-with-parent) and stops writing to its launcher's pipes. Only
     * the launching client may do this; Beebium.detach() calls it.
     *
     * @returns Whether a --exit-with-parent watch was released.
     * @throws BeebiumError if this client did not launch the server.
     */
    async releaseFromLauncher(): Promise<boolean> {
        const metadata = new Metadata();
        if (this.instanceUuid) {
            metadata.set("x-beebium-instance-uuid", this.instanceUuid);
        }
        try {
            const response = await promisifyWithMetadata<{}, { watchReleased: boolean }>(
                this.stub as unknown as Record<string, Function>,
                "releaseFromLauncher",
                {},
                metadata,
            );
            return response.watchReleased;
        } catch (error) {
            if ((error as { code?: number }).code === grpcStatus.PERMISSION_DENIED) {
                throw new BeebiumError(
                    `cannot release the server: ${(error as { details?: string }).details ?? ""}`,
                );
            }
            throw error;
        }
    }

    /** Get the current mDNS service advertisement state. */
    async getAdvertisementState(): Promise<AdvertisementState> {
        const response = await promisify<{}, { state?: ProtoAdvertisementState }>(
            this.stub as unknown as Record<string, Function>,
            "getAdvertisementState",
            {},
        );
        if (!response.state) {
            throw new Error("Server returned no advertisement state");
        }
        return toAdvertisementState(response.state);
    }

    /** Enable or disable mDNS service advertisement. Returns the resulting state. */
    async setAdvertisement(enabled: boolean): Promise<AdvertisementState> {
        const response = await promisify<{ enabled: boolean }, { state?: ProtoAdvertisementState }>(
            this.stub as unknown as Record<string, Function>,
            "setAdvertisement",
            { enabled },
        );
        if (!response.state) {
            throw new Error("Server returned no advertisement state");
        }
        return toAdvertisementState(response.state);
    }

    /**
     * Set the runtime emulation speed multiplier.
     *
     * `0.0` means unlimited speed, `1.0` is real-time. Returns the resulting
     * multiplier echoed by the server.
     */
    async setSpeedMultiplier(speedMultiplier: number): Promise<number> {
        const response = await promisify<{ speedMultiplier: number }, { speedMultiplier: number }>(
            this.stub as unknown as Record<string, Function>,
            "setSpeedMultiplier",
            { speedMultiplier },
        );
        return response.speedMultiplier;
    }

    /**
     * Get a snapshot of emulation pacing and speed headroom.
     *
     * `estimatedMaxSpeedMultiplier` is an upper-bound estimate of the fastest
     * the host can currently run the emulation, derived from the proportion of
     * wall-clock time spent computing rather than sleeping. It is `0.0` when no
     * estimate is available yet (idle/paused, or the first pacing window has
     * not elapsed).
     *
     * The fields are sampled over the server's pacing window (~5s), so poll at
     * a low rate (e.g. once per second for a speed slider) rather than treating
     * it as a high-frequency stream.
     */
    async getPacingStats(): Promise<PacingStats> {
        const response = await promisify<{}, ProtoPacingStats>(
            this.stub as unknown as Record<string, Function>,
            "getPacingStats",
            {},
        );
        return {
            ticksExecuted: response.ticksExecuted,
            ticksIoSkipped: response.ticksIoSkipped,
            controllerDrift: response.controllerDrift,
            controllerIntegral: response.controllerIntegral,
            speedMultiplier: response.speedMultiplier,
            achievedSpeedMultiplier: response.achievedSpeedMultiplier,
            estimatedMaxSpeedMultiplier: response.estimatedMaxSpeedMultiplier,
        };
    }
}
