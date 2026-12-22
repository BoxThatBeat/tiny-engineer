import { createInterface } from "node:readline";

import { serialRequest } from "../daemon/robot.js";
import { parseCommonArgs } from "../util/args.js";

export const BOP_MIN_BPM = 40;
export const BOP_MAX_BPM = 240;
export const BOP_DEFAULT_DEPTH = 0.15;

/** How long the host daemon may wait for the robot's reply. */
const ROBOT_TIMEOUT_MS = 1000;
/** Bound on one whole request, so a missing robot does not stall the sender. */
const REQUEST_TIMEOUT_MS = 3000;

const HELP = `Usage: tiny-engineer bop <bpm> [--depth <0..1>] [--sway <0..1>] [--drum <0..1>]
                         [--next-beat-ms <ms>]
       tiny-engineer bop stop
       tiny-engineer bop --stdin

Nod the head to a beat. The nod shows only while the robot is awake on the
idle pose (animation none); other animations keep the joints. USB serial only.

  <bpm>                 ${BOP_MIN_BPM}-${BOP_MAX_BPM} beats per minute
  --depth <0..1>        Nod: share of the way from rest to the head's lower
                        limit (default ${BOP_DEFAULT_DEPTH})
  --sway <0..1>         Also turn the neck: one side, middle, other side,
                        middle, a beat each. Share of the way from the middle
                        to the neck's limit (default 0 = no sway)
  --drum <0..1>         Also drum on the desk, left hand then right hand, a
                        beat each. Share of the hand's range it lifts
                        (default 0 = no drumming)
  --next-beat-ms <ms>   Time from now to a beat (default 0)
  --port <path>         Serial port

The robot stops nodding 3 s after the last request, so repeat it about once a
second while the music plays. bop stop ends it sooner.

--stdin reads one JSON object per line and prints one reply line for each:
  {"bpm":120,"beat_at":1766354400123,"depth":0.15,"sway":0.25,"drum":0}
  {"stop":true}
beat_at is the wall-clock time of any beat (ms since the Unix epoch, past or
future). depth, sway and drum are optional. A line that arrives while a request is on its way replaces an older
line still waiting.
`;

/**
 * @param {unknown} value
 * @returns {value is number}
 */
function isNumber(value) {
  return typeof value === "number" && Number.isFinite(value);
}

/**
 * @param {number} bpm
 * @returns {string | null}
 */
function bpmError(bpm) {
  return isNumber(bpm) && bpm >= BOP_MIN_BPM && bpm <= BOP_MAX_BPM
    ? null
    : `bpm must be ${BOP_MIN_BPM}-${BOP_MAX_BPM}`;
}

/**
 * @param {"depth" | "sway" | "drum"} name
 * @param {number} amount
 * @returns {string | null}
 */
function amountError(name, amount) {
  return isNumber(amount) && amount >= 0 && amount <= 1 ? null : `${name} must be 0-1`;
}

/**
 * @param {{ depth: number, sway: number, drum: number }} amounts
 * @returns {string | null}
 */
function amountsError({ depth, sway, drum }) {
  return amountError("depth", depth) ?? amountError("sway", sway) ?? amountError("drum", drum);
}

/**
 * Time from `nowMs` to the next beat of a grid that has a beat at `beatAtMs`.
 * @param {number} beatAtMs
 * @param {number} bpm
 * @param {number} nowMs
 * @returns {number} whole ms, from 0 to one beat
 */
export function nextBeatMs(beatAtMs, bpm, nowMs) {
  const period = 60000 / bpm;
  const ahead = (beatAtMs - nowMs) % period;
  return Math.round(ahead < 0 ? ahead + period : ahead);
}

/**
 * @typedef {{ stop: true } | {
 *   stop: false,
 *   bpm: number,
 *   beatAt: number,
 *   depth: number,
 *   sway: number,
 *   drum: number,
 * }} BopCommand
 */

/**
 * One line of `bop --stdin`.
 * @param {string} line
 * @returns {{ command?: BopCommand, error?: string }}
 */
export function parseBopLine(line) {
  /** @type {unknown} */
  let parsed;
  try {
    parsed = JSON.parse(line);
  } catch {
    return { error: "line is not JSON" };
  }
  if (parsed === null || typeof parsed !== "object" || Array.isArray(parsed)) {
    return { error: "line must be a JSON object" };
  }
  const fields = /** @type {Record<string, unknown>} */ (parsed);
  if (fields.stop === true) return { command: { stop: true } };

  const bpm = /** @type {number} */ (fields.bpm);
  const amounts = {
    depth: /** @type {number} */ (fields.depth ?? BOP_DEFAULT_DEPTH),
    sway: /** @type {number} */ (fields.sway ?? 0),
    drum: /** @type {number} */ (fields.drum ?? 0),
  };
  const error = bpmError(bpm) ?? amountsError(amounts);
  if (error) return { error };
  if (!isNumber(fields.beat_at)) return { error: "beat_at must be a time in ms" };
  return { command: { stop: false, bpm, beatAt: fields.beat_at, ...amounts } };
}

/**
 * @param {string[]} argv
 * @returns {{
 *   help: boolean,
 *   port?: string,
 *   stdin: boolean,
 *   stop: boolean,
 *   bpm?: number,
 *   depth: number,
 *   sway: number,
 *   drum: number,
 *   nextBeat: number,
 *   error?: string,
 * }}
 */
export function parseBopArgs(argv) {
  let stdin = false;
  /** @type {string | undefined} */
  let numberError;
  /** @type {Record<string, number>} */
  const numbers = { "--depth": BOP_DEFAULT_DEPTH, "--sway": 0, "--drum": 0, "--next-beat-ms": 0 };
  /** @type {string[]} */
  const common = [];

  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    const eq = arg.indexOf("=");
    const flag = eq > 0 ? arg.slice(0, eq) : arg;
    if (arg === "--stdin") {
      stdin = true;
      continue;
    }
    if (flag in numbers) {
      const raw = eq > 0 ? arg.slice(eq + 1) : argv[++i];
      numbers[flag] = raw === undefined || raw === "" ? Number.NaN : Number(raw);
      if (Number.isNaN(numbers[flag])) numberError ??= `${flag} requires a number`;
      continue;
    }
    common.push(arg);
  }

  const amounts = { depth: numbers["--depth"], sway: numbers["--sway"], drum: numbers["--drum"] };
  const nextBeat = numbers["--next-beat-ms"];
  const opts = parseCommonArgs(common);
  const base = { help: opts.help, port: opts.port, stdin, stop: false, ...amounts, nextBeat };
  if (numberError) return { ...base, error: numberError };
  if (opts.error) return { ...base, error: opts.error };
  if (opts.help) return base;
  if (opts.url !== undefined || (opts.transport !== undefined && opts.transport !== "serial")) {
    return { ...base, error: "bop works over USB serial only" };
  }
  if (stdin) {
    return opts.rest.length === 0 ? base : { ...base, error: "bop --stdin takes no other arguments" };
  }
  if (opts.rest.length === 1 && opts.rest[0] === "stop") return { ...base, stop: true };
  if (opts.rest.length !== 1) return { ...base, error: "bop needs <bpm>, stop or --stdin" };

  const bpm = Number(opts.rest[0]);
  const error = bpmError(bpm) ?? amountsError(amounts);
  if (error) return { ...base, error };
  if (!Number.isInteger(nextBeat) || nextBeat < 0 || nextBeat > 10000) {
    return { ...base, error: "--next-beat-ms must be a whole number 0-10000" };
  }
  return { ...base, bpm };
}

/**
 * @typedef {(op: string, fields: Record<string, unknown>) => Promise<Record<string, unknown>>} BopSend
 */

/**
 * Sends one command. The time to the next beat is worked out here, as late
 * as possible, so a line that waited does not arrive off the beat.
 * @param {BopCommand} command
 * @param {BopSend} send
 * @param {() => number} [now]
 * @returns {Promise<Record<string, unknown>>}
 */
export async function sendBop(command, send, now = Date.now) {
  try {
    if (command.stop) return await send("bop.stop", {});
    return await send("bop", {
      bpm: command.bpm,
      next_beat_ms: nextBeatMs(command.beatAt, command.bpm, now()),
      depth: command.depth,
      sway: command.sway,
      drum: command.drum,
    });
  } catch (err) {
    return { ok: false, error: err instanceof Error ? err.message : String(err) };
  }
}

/**
 * Sends each line of `input` as it comes. While one request is on its way,
 * only the newest waiting line is kept: an older beat is out of date.
 * @param {AsyncIterable<string>} input
 * @param {BopSend} send
 * @param {(reply: Record<string, unknown>) => void} print
 * @param {() => number} [now]
 */
export async function followBopLines(input, send, print, now = Date.now) {
  /** @type {BopCommand | null} */
  let waiting = null;
  /** @type {Promise<void> | null} */
  let sending = null;

  const drain = async () => {
    while (waiting) {
      const command = waiting;
      waiting = null;
      print(await sendBop(command, send, now));
    }
    sending = null;
  };

  for await (const line of input) {
    if (!line.trim()) continue;
    const { command, error } = parseBopLine(line);
    if (!command) {
      print({ ok: false, error });
      continue;
    }
    waiting = command;
    sending ??= drain();
  }
  await sending;
}

/**
 * @param {string | undefined} port
 * @returns {BopSend}
 */
function serialSender(port) {
  return (op, fields) =>
    serialRequest(op, fields, {
      port: port ?? null,
      timeoutMs: REQUEST_TIMEOUT_MS,
      robotTimeoutMs: ROBOT_TIMEOUT_MS,
    });
}

/**
 * @param {Record<string, unknown>} reply
 * @returns {string}
 */
function replyError(reply) {
  if (reply.error === "unknown op") return "this firmware has no bop: update the firmware";
  return typeof reply.error === "string" ? reply.error : "bop failed";
}

/**
 * @param {import("../util/output.js").Output} out
 * @param {string[]} argv
 */
export async function runBop(out, argv) {
  const opts = parseBopArgs(argv);
  if (opts.error) {
    out.error(opts.error);
    process.exitCode = 1;
    return;
  }
  if (opts.help) {
    console.log(HELP);
    return;
  }

  const send = serialSender(opts.port);

  if (opts.stdin) {
    const lines = createInterface({ input: process.stdin, crlfDelay: Infinity });
    await followBopLines(lines, send, (reply) => console.log(JSON.stringify(reply)));
    return;
  }

  /** @type {BopCommand} */
  const command = opts.stop
    ? { stop: true }
    : {
        stop: false,
        bpm: /** @type {number} */ (opts.bpm),
        beatAt: Date.now() + opts.nextBeat,
        depth: opts.depth,
        sway: opts.sway,
        drum: opts.drum,
      };
  const reply = await sendBop(command, send);
  if (reply.ok === false) {
    out.error(replyError(reply));
    process.exitCode = 1;
    return;
  }
  if (opts.stop) {
    out.ok("bop stopped");
  } else if (reply.animation === "none") {
    out.ok(`bop ${opts.bpm} bpm, depth ${opts.depth}`);
  } else {
    out.ok(`bop ${opts.bpm} bpm set; the robot is on ${String(reply.animation)}, so it waits for idle`);
  }
  process.exitCode = 0;
}
