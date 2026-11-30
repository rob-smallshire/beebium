/**
 * SAA5050 teletext character generator access for the Beebium TypeScript client.
 */

import type { DeviceInspectionClient } from "./generated/debugger.js";
import type {
    Saa5050State as ProtoSaa5050State,
    GetSaa5050StateRequest,
} from "./generated/debugger.js";
import { promisify } from "./call-utils.js";

/** The flash cycle's length, and how many of its fields hide flashing text. */
export const FLASH_CYCLE_FIELDS = 64;
export const FLASH_HIDDEN_FIELDS = 16;

/** The SAA5050's character sets. */
export type Saa5050CharacterSet = "alpha" | "contiguous-graphics" | "separated-graphics";

/**
 * A snapshot of the SAA5050, the Mode 7 character generator. The attributes
 * are those in force at this point of the line; the chip clears them at the
 * start of every line, so between lines they read as the defaults.
 */
export interface Saa5050State {
    /** The chip's line within the character row, 0-9 (cleared by DEW, advanced by LOSE). */
    line: number;
    /** CRS, from the 6845's RA0: which of each font line's two rounded lines is drawn. */
    crs: boolean;
    /** The line of the 20-line expanded glyph: 2 x line + CRS. */
    glyphLine: number;
    /** The flash cycle's field count, 0-63, stepped at each DEW leading edge. */
    flashField: number;
    /** Whether flashing characters show on this field (hidden for fields 0-15). */
    flashVisible: boolean;
    /** Foreground colour, 0-7. */
    foreground: number;
    /** Background colour, 0-7. */
    background: number;
    /** Alpha, or the graphics set in use. */
    characterSet: Saa5050CharacterSet;
    /** Contiguous or separated: the set the graphics codes select. */
    graphicsCharacterSet: Saa5050CharacterSet;
    /** Flash is set and the cycle is in its hidden phase. */
    textHiddenByFlash: boolean;
    /** Conceal Display. */
    conceal: boolean;
    /** Hold Graphics. */
    hold: boolean;
    /** The code of the mosaic Hold Graphics shows, 0 for none. */
    heldCharacter: number;
    /** Double Height is set. */
    doubleHeight: boolean;
    /** Double Height was set somewhere on this row. */
    rowHasDoubleHeight: boolean;
    /** This row is the bottom half of a double-height row. */
    doubleHeightBottomHalf: boolean;
}

function toCharacterSet(value: number): Saa5050CharacterSet {
    switch (value) {
        case 1: return "contiguous-graphics";
        case 2: return "separated-graphics";
        default: return "alpha";
    }
}

/** Format an SAA5050 state snapshot for display. */
export function formatSaa5050State(s: Saa5050State): string {
    const flags = [
        s.textHiddenByFlash ? "flash-hidden" : "",
        s.conceal ? "conceal" : "",
        s.hold ? "hold" : "",
        s.doubleHeight ? "double-height" : "",
        s.rowHasDoubleHeight ? "row-double-height" : "",
        s.doubleHeightBottomHalf ? "bottom-half" : "",
        s.hold ? `held 0x${s.heldCharacter.toString(16).padStart(2, "0")}` : "",
    ].filter(f => f !== "");
    return (
        `Line ${s.line} (glyph line ${s.glyphLine}, CRS ${s.crs ? 1 : 0})\n` +
        `Flash field ${s.flashField}/${FLASH_CYCLE_FIELDS} (${s.flashVisible ? "visible" : "hidden"})\n` +
        `Colours fg ${s.foreground} bg ${s.background}, ${s.characterSet} (graphics ${s.graphicsCharacterSet})\n` +
        `Attributes: ${flags.length > 0 ? flags.join(", ") : "none"}`
    );
}

function toSaa5050State(proto: ProtoSaa5050State): Saa5050State {
    return {
        line: proto.line,
        crs: proto.crs,
        glyphLine: proto.glyphLine,
        flashField: proto.flashField,
        flashVisible: proto.flashVisible,
        foreground: proto.foreground,
        background: proto.background,
        characterSet: toCharacterSet(proto.characterSet),
        graphicsCharacterSet: toCharacterSet(proto.graphicsCharacterSet),
        textHiddenByFlash: proto.textHiddenByFlash,
        conceal: proto.conceal,
        hold: proto.hold,
        heldCharacter: proto.heldCharacter,
        doubleHeight: proto.doubleHeight,
        rowHasDoubleHeight: proto.rowHasDoubleHeight,
        doubleHeightBottomHalf: proto.doubleHeightBottomHalf,
    };
}

/** The SAA5050 teletext character generator (Mode 7). */
export class Saa5050 {
    private readonly stub: DeviceInspectionClient;

    constructor(stub: DeviceInspectionClient) {
        this.stub = stub;
    }

    /** Get the chip's current state. */
    async getState(): Promise<Saa5050State> {
        const response = await promisify<GetSaa5050StateRequest, ProtoSaa5050State>(
            this.stub as unknown as Record<string, Function>,
            "getSaa5050State",
            {},
        );
        return toSaa5050State(response);
    }
}
