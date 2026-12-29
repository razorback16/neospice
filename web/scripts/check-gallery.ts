import assert from "node:assert/strict";
import { mkdtemp, writeFile, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { resolve, join } from "node:path";
import { pathToFileURL } from "node:url";
import { spawnSync } from "node:child_process";
import { GALLERY } from "../src/gallery";
import { compile, analysisOptions } from "../src/netlist";
import { clone } from "../src/model";
import type { Complex, Result } from "../src/simulation";
const source = resolve(process.env.WASM_DIR || "public/simulator");
const { createNeospice } = await import(
  pathToFileURL(join(source, "neospice-api.mjs")).href
);
const { Circuit } = await createNeospice({ print() {}, printErr() {} });
const reference = process.env.GALLERY_REFERENCE;
if (process.argv.includes("--reference") && !reference)
  throw new Error(
    "Set GALLERY_REFERENCE to the neospice_gallery_reference executable.",
  );
type Signals = {
  t: number[];
  v: (net: string) => number[];
  /** Times at which a signal rises through a level. */
  rises: (values: number[], level: number) => number[];
  after: (values: number[], start: number) => number[];
  at: (values: number[], time: number) => number;
  i: (name: string) => number[];
  d: (net: string) => { time: number; state: string }[];
};
function signals(result: Result, t: number[]): Signals {
  const at = (values: number[], time: number) =>
    values[
      Math.max(
        0,
        t.findLastIndex((x) => x <= time),
      )
    ];
  return {
    t,
    at,
    v: (net) => result.voltages[`v(${net})`] as number[],
    i: (name) => result.currents[`i(${name})`] as number[],
    rises: (values, level) =>
      t.filter((_, i) => i > 0 && values[i - 1] < level && values[i] >= level),
    after: (values, start) => values.filter((_, i) => t[i] > start),
    d: (net) => {
      const trace = result.digital![net];
      return trace.time.map((time, i) => ({ time, state: trace.state[i] }));
    },
  };
}
const near = (value: number, expected: number, relative: number) =>
  assert.ok(
    Math.abs(value / expected - 1) < relative,
    `${value} is not within ${relative * 100} % of ${expected}`,
  );
const period = (times: number[]) =>
  (times.at(-1)! - times[0]) / (times.length - 1);
const range = (values: number[]) => [Math.min(...values), Math.max(...values)];
/** What each circuit must do, from its component values. */
const EXPECTED: Record<string, (s: Signals) => void> = {
  "rc-filter": ({ v }) => near(v("out").at(-1)!, 10 / 11, 3e-5),
  "bridge-rectifier": ({ v }) => assert.ok(v("out").at(-1)! > 3),
  "ring-oscillator": ({ v, at }) => {
    const [low, high] = range(v("n1"));
    assert.ok(high - low > 1.5);
    // Released from 0 V, the first stage switches in one gate delay.
    assert.ok(at(v("n1"), 111e-12) > 1.5, "The oscillation must start at once");
  },
  "comparator-oscillator": ({ v, rises, after }) => {
    const [low, high] = range(v("out"));
    assert.ok(low < 0.05 && high > 4.95);
    const [lower, upper] = range(v("threshold"));
    assert.ok(lower > 1.6 && upper < 3.4);
    const times = rises(v("out"), 2.5).filter((time) => time > 1e-6);
    assert.ok(times.length >= 6, "Comparator must sustain oscillation");
    // Ideal equal divider: T = 2 RC ln(2); allow for the output response.
    near(period(times), 2 * 6800 * 100e-12 * Math.log(2), 0.1);
    const [bottom, top] = range(after(v("cap"), 2e-6));
    assert.ok(bottom > 1.5 && top < 3.5);
  },
  "differential-pair": ({ v }) => {
    const [low, high] = range(v("outp"));
    // Tail current 1.13 mA: each side has gm = I / (4 VT) toward its output.
    near((high - low) / 0.02, (10e3 * 1.13e-3) / (4 * 0.02585), 0.1);
    v("outn").forEach((n, i) =>
      assert.ok(Math.abs(n + v("outp")[i] - 12.7) < 0.3),
    );
  },
  "push-pull": ({ v }) => {
    const [low, high] = range(v("out"));
    assert.ok(high > 1.1 && high < 1.5 && Math.abs(high + low) < 0.05);
    // Dead band: small inputs do not reach the load.
    v("in").forEach((x, i) => {
      if (Math.abs(x) < 0.4) assert.ok(Math.abs(v("out")[i]) < 0.02);
    });
  },
  "triangle-generator": ({ v, rises, after }) => {
    near(period(rises(v("sq"), 2.5)), 4 * 10e3 * 10e-9 * (10 / 20), 0.05);
    const [low, high] = range(after(v("tri"), 0.2e-3));
    near(low, 1.25, 0.05);
    near(high, 3.75, 0.05);
  },
  "buck-converter": ({ v, i, after }) => {
    const settled = after(v("out"), 0.8e-3);
    const mean = settled.reduce((a, b) => a + b) / settled.length;
    // Duty 44 % of 12 V, less the diode drop for the rest of the cycle.
    near(mean, 0.44 * 12 - 0.56 * 0.8, 0.05);
    const [low, high] = range(after(i("l1"), 0.8e-3));
    near(high - low, ((12 - mean) * 4.4e-6) / 47e-6, 0.1);
  },
  "edge-detector": ({ d }) => {
    const changes = d("edge").slice(1);
    const pulses = changes.filter((c) => c.state === "1");
    assert.equal(pulses.length, 6);
    for (const pulse of pulses) {
      const end = changes.find((c) => c.time > pulse.time);
      if (end) near(end.time - pulse.time, Math.log(2) * 1e-6, 0.05);
    }
  },
  "counter-dac": ({ v, at, d }) => {
    const bit = (net: string, time: number) =>
      Number(d(net).findLast((c) => c.time <= time)!.state);
    for (let count = 1; count < 17; count++) {
      const time = (1 + 2 * count) * 1e-6 - 0.1e-6;
      const value = bit("q0", time) + 2 * bit("q1", time) + 4 * bit("q2", time);
      assert.equal(value, count % 8, `Count at ${time} s`);
      assert.ok(Math.abs(at(v("dac"), time) - (5 * value) / 8) < 0.01);
    }
  },
  "timer-555": ({ v, d, after }) => {
    const ups = d("out").filter((c) => c.state === "1" && c.time > 0);
    near(period(ups.map((c) => c.time)), Math.log(2) * 21e3 * 10e-9, 0.05);
    const [low, high] = range(after(v("cap"), 150e-6));
    near(low, 5 / 3, 0.05);
    near(high, 10 / 3, 0.05);
  },
  "sigma-delta": ({ v, at, d }) => {
    // The filtered bit stream follows the input, delayed by the filter.
    for (let time = 0.6e-3; time < 2e-3; time += 1e-4)
      assert.ok(
        Math.abs(at(v("out"), time) - at(v("in"), time - 1e-4)) < 0.6,
        `Output at ${time} s`,
      );
    assert.ok(d("bits").length > 100);
  },
  "flash-adc": ({ v, at, d }) => {
    const bit = (net: string, time: number) =>
      Number(d(net).findLast((c) => c.time <= time)!.state);
    for (let time = 5e-6; time < 2e-3; time += 13e-6) {
      const input = at(v("in"), time) / 1.25;
      // Skip the moments next to a threshold.
      if (Math.abs(input - Math.round(input)) < 0.05) continue;
      const code = 2 * bit("b1", time) + bit("b0", time);
      assert.equal(code, Math.floor(input), `Code at ${time} s`);
    }
  },
};
const directory = await mkdtemp(join(tmpdir(), "neospice-gallery-"));
let failures = 0;
try {
  for (const example of GALLERY) {
    const doc = example.document;
    const { text } = compile(doc);
    const circuit = new Circuit(text);
    try {
      const options = analysisOptions(doc.analysis);
      const result: Result =
        doc.analysis.mode === "ac"
          ? circuit.ac(options)
          : doc.analysis.mode === "transient"
            ? circuit.transient(options)
            : circuit.dc();
      assert.ok(result.status.converged, `${example.id} did not converge`);
      const axis = result.time ?? result.frequency ?? [];
      assert.ok(axis.length > 20);
      axis.forEach((v, i) =>
        assert.ok(Number.isFinite(v) && (!i || v > axis[i - 1])),
      );
      for (const [key, values] of Object.entries({
        ...result.voltages,
        ...result.currents,
      })) {
        assert.ok(Array.isArray(values));
        assert.equal(values.length, axis.length);
        for (const v of values)
          assert.ok(
            typeof v === "number"
              ? Number.isFinite(v)
              : Number.isFinite(v.real) && Number.isFinite(v.imag),
            `${key} has nonfinite data`,
          );
      }
      const digital = result.digital ?? {};
      for (const [node, trace] of Object.entries(digital)) {
        assert.ok(trace.time.length, `${node} has no logic state`);
        assert.equal(trace.state.length, trace.time.length);
        trace.time.forEach((t, i) =>
          assert.ok(Number.isFinite(t) && (!i || t >= trace.time[i - 1])),
        );
        for (const state of trace.state)
          assert.ok(["0", "1", "U"].includes(state), `${node} is ${state}`);
      }
      assert.equal(Object.keys(digital).length > 0, example.group === "mixed");
      for (const key of doc.probes)
        assert.ok(
          result.voltages[key] ??
            result.currents[key] ??
            digital[/^d\((.+)\)$/.exec(key)?.[1] ?? ""],
          `Missing probe ${key}`,
        );
      EXPECTED[example.id]?.(signals(result, axis));
      console.log(`${example.id}: WASM converged, ${axis.length} samples`);
      if (reference) {
        const deck = join(directory, example.id + ".cir");
        const actual = join(directory, example.id + ".txt");
        await writeFile(deck, text);
        const voltages = Object.entries(result.voltages),
          currents = Object.entries(result.currents);
        const lines = [
          `${doc.analysis.mode} ${axis.length} ${voltages.length} ${currents.length} ${Object.keys(digital).length}`,
          axis.join(" "),
        ];
        for (const [key, values] of [...voltages, ...currents])
          lines.push(
            key +
              " " +
              (values as (number | Complex)[])
                .flatMap((v) =>
                  typeof v === "number" ? [v] : [v.real, v.imag],
                )
                .join(" "),
          );
        for (const [node, trace] of Object.entries(digital))
          lines.push(
            `${node} ${trace.time.length} ` +
              trace.time
                .map((t, i) => `${t} ${trace.state[i]}${trace.strength[i]}`)
                .join(" "),
          );
        await writeFile(actual, lines.join("\n"));
        const r = spawnSync(resolve(reference), [deck, actual, example.id], {
          encoding: "utf8",
          timeout: 30000,
        });
        process.stdout.write(r.stdout || "");
        if (r.status !== 0) {
          failures++;
          process.stderr.write(r.stderr || String(r.error || ""));
        }
      }
      // Check that every exposed tuning range remains loadable and convergent.
      for (const tune of example.tunes)
        for (const value of [tune.min, tune.max]) {
          const changed = clone(doc);
          changed.components.find((c) => c.id === tune.part)!.props[
            tune.property
          ] = String(value);
          const c = new Circuit(compile(changed).text);
          try {
            const o = analysisOptions(changed.analysis);
            const r = changed.analysis.mode === "ac" ? c.ac(o) : c.transient(o);
            assert.ok(
              r.status.converged,
              `${example.id}: ${tune.part}=${value}`,
            );
          } finally {
            c.dispose();
          }
        }
    } catch (e) {
      failures++;
      console.error(`${example.id}:`, e);
    } finally {
      circuit.dispose();
    }
  }
} finally {
  await rm(directory, { recursive: true, force: true });
}
assert.equal(failures, 0, `${failures} gallery checks failed`);
console.log(
  `All ${GALLERY.length} gallery circuits and ${GALLERY.reduce((sum, e) => sum + e.tunes.length * 2, 0)} tuning endpoints passed${reference ? " with ngspice 47 comparisons" : ""}.`,
);
