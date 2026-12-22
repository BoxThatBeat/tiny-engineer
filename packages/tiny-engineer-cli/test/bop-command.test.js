import test from "node:test";
import assert from "node:assert/strict";

import {
  BOP_DEFAULT_DEPTH,
  followBopLines,
  nextBeatMs,
  parseBopArgs,
  parseBopLine,
  runBop,
  sendBop,
} from "../src/commands/bop.js";
import { createOutput } from "../src/util/output.js";
import { createStyle } from "../src/util/style.js";

/**
 * @param {string[]} lines
 */
async function* linesOf(lines) {
  for (const line of lines) yield line;
}

test("nextBeatMs counts to the next beat of the grid", () => {
  // 120 bpm: a beat every 500 ms.
  assert.equal(nextBeatMs(10_000, 120, 10_000), 0);
  assert.equal(nextBeatMs(10_200, 120, 10_000), 200);
  assert.equal(nextBeatMs(10_000, 120, 10_100), 400);
  // A beat far in the past or the future is the same grid.
  assert.equal(nextBeatMs(10_000, 120, 70_100), 400);
  assert.equal(nextBeatMs(70_200, 120, 10_000), 200);
});

test("nextBeatMs stays inside one beat for a period that is not whole ms", () => {
  const period = 60000 / 130;
  for (let now = 0; now < 5000; now += 37) {
    const ms = nextBeatMs(1234, 130, now);
    assert.ok(ms >= 0 && ms <= Math.ceil(period), `${ms} at ${now}`);
  }
});

test("parseBopLine reads a beat and fills the default depth", () => {
  assert.deepEqual(parseBopLine('{"bpm":120,"beat_at":5000}'), {
    command: { stop: false, bpm: 120, beatAt: 5000, depth: BOP_DEFAULT_DEPTH, sway: 0, drum: 0 },
  });
  assert.deepEqual(parseBopLine('{"bpm":96.5,"beat_at":5000,"depth":0.3,"sway":0.2,"drum":0.1}'), {
    command: { stop: false, bpm: 96.5, beatAt: 5000, depth: 0.3, sway: 0.2, drum: 0.1 },
  });
  assert.deepEqual(parseBopLine('{"stop":true}'), { command: { stop: true } });
});

test("parseBopLine refuses bad lines", () => {
  assert.equal(parseBopLine("nope").error, "line is not JSON");
  assert.equal(parseBopLine("[1]").error, "line must be a JSON object");
  assert.match(String(parseBopLine('{"bpm":10,"beat_at":1}').error), /bpm must be/);
  assert.match(String(parseBopLine('{"bpm":"120","beat_at":1}').error), /bpm must be/);
  assert.match(String(parseBopLine('{"bpm":120,"beat_at":1,"depth":2}').error), /depth must be/);
  assert.match(String(parseBopLine('{"bpm":120,"beat_at":1,"sway":-1}').error), /sway must be/);
  assert.match(String(parseBopLine('{"bpm":120,"beat_at":1,"drum":"x"}').error), /drum must be/);
  assert.match(String(parseBopLine('{"bpm":120}').error), /beat_at/);
});

test("parseBopArgs reads bpm, depth and next beat", () => {
  const opts = parseBopArgs(["120", "--depth", "0.2", "--next-beat-ms=250", "--port", "/dev/ttyACM0"]);
  assert.equal(opts.error, undefined);
  assert.equal(opts.bpm, 120);
  assert.equal(opts.depth, 0.2);
  assert.equal(opts.sway, 0);
  assert.equal(opts.drum, 0);
  assert.equal(opts.nextBeat, 250);
  const more = parseBopArgs(["96", "--sway=0.3", "--drum", "0.1"]);
  assert.equal(more.error, undefined);
  assert.equal(more.sway, 0.3);
  assert.equal(more.drum, 0.1);
  assert.equal(opts.port, "/dev/ttyACM0");
  assert.equal(parseBopArgs(["stop"]).stop, true);
  assert.equal(parseBopArgs(["--stdin"]).stdin, true);
});

test("parseBopArgs refuses bad input", () => {
  assert.match(String(parseBopArgs([]).error), /needs <bpm>/);
  assert.match(String(parseBopArgs(["300"]).error), /bpm must be/);
  assert.match(String(parseBopArgs(["fast"]).error), /bpm must be/);
  assert.match(String(parseBopArgs(["120", "--depth", "1.5"]).error), /depth must be/);
  assert.match(String(parseBopArgs(["120", "--depth"]).error), /--depth requires a number/);
  assert.match(String(parseBopArgs(["120", "--sway", "2"]).error), /sway must be/);
  assert.match(String(parseBopArgs(["120", "--drum=lots"]).error), /--drum requires a number/);
  assert.match(String(parseBopArgs(["120", "--next-beat-ms", "-5"]).error), /next-beat-ms/);
  assert.match(String(parseBopArgs(["120", "--transport", "http"]).error), /serial only/);
  assert.match(String(parseBopArgs(["120", "--url", "http://robot"]).error), /serial only/);
  assert.match(String(parseBopArgs(["--stdin", "120"]).error), /no other arguments/);
  assert.match(String(parseBopArgs(["120", "--nope"]).error), /unknown argument/i);
});

test("sendBop works out the next beat when it sends", async () => {
  /** @type {Array<[string, Record<string, unknown>]>} */
  const sent = [];
  const send = async (/** @type {string} */ op, /** @type {Record<string, unknown>} */ fields) => {
    sent.push([op, fields]);
    return { ok: true };
  };
  await sendBop(
    { stop: false, bpm: 120, beatAt: 10_000, depth: 0.2, sway: 0.3, drum: 0 },
    send,
    () => 10_100,
  );
  await sendBop({ stop: true }, send);
  assert.deepEqual(sent, [
    ["bop", { bpm: 120, next_beat_ms: 400, depth: 0.2, sway: 0.3, drum: 0 }],
    ["bop.stop", {}],
  ]);
});

test("sendBop turns a failed request into a reply", async () => {
  const reply = await sendBop({ stop: true }, async () => {
    throw new Error("serial link down");
  });
  assert.deepEqual(reply, { ok: false, error: "serial link down" });
});

test("followBopLines sends lines in order and reports bad ones", async () => {
  /** @type {string[]} */
  const ops = [];
  /** @type {Record<string, unknown>[]} */
  const replies = [];
  await followBopLines(
    linesOf(['{"bpm":120,"beat_at":0}', "", "junk", '{"stop":true}']),
    async (op) => {
      ops.push(op);
      return { ok: true };
    },
    (reply) => replies.push(reply),
  );
  assert.equal(ops.at(-1), "bop.stop");
  assert.ok(replies.some((r) => r.error === "line is not JSON"));
  assert.ok(replies.some((r) => r.ok === true));
});

test("followBopLines keeps only the newest line while a request is on its way", async () => {
  /** @type {number[]} */
  const sentBpm = [];
  /** @type {(() => void) | undefined} */
  let release;
  const firstDone = new Promise((resolve) => {
    release = () => resolve(undefined);
  });

  async function* input() {
    yield '{"bpm":100,"beat_at":0}';
    // Let the first request start, then pile up two lines behind it.
    await new Promise((resolve) => setImmediate(resolve));
    yield '{"bpm":110,"beat_at":0}';
    yield '{"bpm":120,"beat_at":0}';
    release?.();
  }

  await followBopLines(
    input(),
    async (_op, fields) => {
      sentBpm.push(/** @type {number} */ (fields.bpm));
      if (sentBpm.length === 1) await firstDone;
      return { ok: true };
    },
    () => {},
  );
  assert.deepEqual(sentBpm, [100, 120]);
});

test("runBop refuses bad arguments before contacting the robot", async () => {
  /** @type {string[]} */
  const errs = [];
  const out = createOutput({
    quiet: false,
    style: createStyle({ color: false }),
    log: () => {},
    error: (m) => errs.push(String(m)),
  });
  await runBop(out, ["999"]);
  assert.equal(process.exitCode, 1);
  assert.ok(errs.some((e) => e.includes("bpm must be")));
  process.exitCode = 0;
});

test("runBop --help prints usage", async () => {
  /** @type {string[]} */
  const logs = [];
  const original = console.log;
  console.log = (...args) => logs.push(args.join(" "));
  const out = createOutput({
    quiet: false,
    style: createStyle({ color: false }),
    log: () => {},
    error: () => {},
  });
  try {
    await runBop(out, ["--help"]);
    assert.ok(logs.some((l) => l.includes("beat_at")));
  } finally {
    console.log = original;
  }
});
