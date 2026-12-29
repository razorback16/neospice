import {
  blankDocument,
  PARTS,
  type CircuitDocument,
  type Component,
  type Kind,
  type Point,
} from "./model";
import { COLORS, clearAnchor } from "./probes";
export type Tune = {
  part: string;
  property: string;
  label: string;
  unit: string;
  min: number;
  max: number;
  log?: boolean;
};
export type Example = {
  id: string;
  number: string;
  title: string;
  group: "analog" | "mixed";
  category: string;
  description: string;
  lesson: string;
  accent: string;
  tunes: Tune[];
  document: CircuitDocument;
};
function builder(id: string, title: string) {
  const d = blankDocument();
  d.id = `example-${id}`;
  d.exampleId = id;
  d.title = title;
  let count = 0;
  const part = (
    id: string,
    kind: Kind,
    x: number,
    y: number,
    rotation = 0,
    props: Record<string, string> = {},
    flip = false,
  ) => {
    const c: Component = {
      id,
      kind,
      x,
      y,
      rotation,
      ...(flip ? { flip } : {}),
      props: { ...PARTS[kind].defaults, ...props },
    };
    d.components.push(c);
    return c;
  };
  const wire = (from: string, to: string, bends: Point[] = []) =>
    d.wires.push({ id: `wire${++count}`, from, to, bends });
  const net = (
    label: string,
    x: number,
    y: number,
    refs: string[],
    initial?: string,
  ) => {
    const id = `junction${++count}`;
    d.junctions.push({
      id,
      x,
      y,
      label,
      ...(initial !== undefined ? { initial } : {}),
    });
    refs.forEach((ref) => wire(id, ref));
    return id;
  };
  const ground = (id: string, x: number, y: number, refs: string[]) => {
    part(id, "G", x, y);
    refs.forEach((ref) => wire(`${id}.g`, ref));
  };
  return { d, part, wire, net, ground };
}
const examples: Omit<Example, "number">[] = [];
/** Adds an example and gives each probe its own color and a clear position. */
function publish(example: Omit<Example, "number" | "id" | "title">) {
  const d = example.document;
  d.probeColors ??= {};
  d.probeAnchors ??= {};
  d.probes.forEach((signal, i) => {
    d.probeColors![signal] ??= COLORS[i % COLORS.length];
    const anchor = d.probeAnchors![signal] ?? clearAnchor(d, signal);
    if (anchor) d.probeAnchors![signal] = anchor;
  });
  examples.push({ ...example, id: d.exampleId!, title: d.title });
}
{
  const { d, part, net, ground } = builder("rc-filter", "RC low-pass filter");
  part("V1", "V", 120, 240, 0, {
    dc: "1",
    wave: "pulse",
    high: "1",
    width: "20m",
    period: "40m",
  });
  part("R1", "R", 340, 160);
  part("C1", "C", 540, 240, 90);
  part("R2", "R", 760, 240, 90, { value: "10k" });
  net("in", 120, 160, ["V1.p", "R1.a"]);
  net("out", 540, 160, ["R1.b", "C1.a", "R2.a"]);
  ground("G1", 120, 360, ["V1.n"]);
  ground("G2", 540, 360, ["C1.b"]);
  ground("G3", 760, 360, ["R2.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = { ...d.analysis, step: "10u", stop: "10m" };
  publish({
    group: "analog",
    category: "FILTERS",
    description: "Small circuit. Smoother signals.",
    lesson:
      "The capacitor takes time to charge. Increase R₁ or C₁ to slow the response and lower the cutoff frequency. The 10 kΩ load slightly reduces the final output.",
    accent: "teal",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "Resistance",
        unit: "Ω",
        min: 100,
        max: 10000,
        log: true,
      },
      {
        part: "C1",
        property: "value",
        label: "Capacitance",
        unit: "F",
        min: 1e-7,
        max: 1e-5,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, net, ground } = builder("rlc-resonator", "RLC resonator");
  part("V1", "V", 120, 240, 0, {
    dc: "0",
    wave: "pulse",
    rise: "1n",
    fall: "1n",
    width: "10m",
    period: "20m",
  });
  part("R1", "R", 320, 160, 0, { value: "100" });
  part("L1", "L", 520, 160, 0, { value: "10m" });
  part("C1", "C", 720, 240, 90, { value: "100n" });
  net("in", 120, 160, ["V1.p", "R1.a"]);
  net("mid", 420, 160, ["R1.b", "L1.a"]);
  net("out", 720, 160, ["L1.b", "C1.a"]);
  ground("G1", 120, 360, ["V1.n"]);
  ground("G2", 720, 360, ["C1.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = {
    ...d.analysis,
    step: "500n",
    stop: "500u",
    start: "10",
    end: "1meg",
  };
  publish({
    group: "analog",
    category: "RESONANCE",
    description: "Watch energy move back and forth.",
    lesson:
      "Energy moves between the inductor and capacitor. Resistance dissipates it: increase R₁ to turn a ringing response into a smoothly damped one.",
    accent: "blue",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "Damping resistance",
        unit: "Ω",
        min: 10,
        max: 1000,
        log: true,
      },
      {
        part: "L1",
        property: "value",
        label: "Inductance",
        unit: "H",
        min: 1e-3,
        max: 1e-1,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "bridge-rectifier",
    "Bridge rectifier",
  );
  part("V1", "V", 120, 260, 0, {
    dc: "0",
    wave: "sin",
    amplitude: "5",
    frequency: "1k",
  });
  part("D1", "D", 340, 140, 270);
  part("D2", "D", 340, 340, 270);
  part("D3", "D", 520, 140, 270);
  part("D4", "D", 520, 340, 270);
  part("R1", "R", 680, 240, 90, { value: "1k" });
  part("C1", "C", 840, 240, 90, { value: "10u" });
  // Two floating AC terminals, DC output on the top rail, grounded return below.
  net("acp", 340, 220, ["V1.p", "D1.a", "D2.b"]);
  const acn = net("acn", 520, 260, ["D3.a", "D4.b"]);
  wire(acn, "V1.n", [
    { x: 240, y: 260 },
    { x: 240, y: 300 },
  ]);
  net("out", 600, 60, ["D1.b", "D3.b", "R1.a", "C1.a"]);
  ground("G1", 600, 420, ["D2.a", "D4.a", "R1.b", "C1.b"]);
  d.probes = ["v(out)", "v(acp)", "v(acn)"];
  d.analysis = { ...d.analysis, step: "5u", stop: "8m" };
  publish({
    group: "analog",
    category: "POWER",
    description: "Turn both halves of AC into DC.",
    lesson:
      "Four diodes steer both input polarities into a positive output. The reservoir capacitor fills near each peak; a larger capacitor or lighter load reduces ripple.",
    accent: "amber",
    tunes: [
      {
        part: "C1",
        property: "value",
        label: "Reservoir capacitor",
        unit: "F",
        min: 1e-6,
        max: 1e-4,
        log: true,
      },
      {
        part: "R1",
        property: "value",
        label: "Load resistance",
        unit: "Ω",
        min: 100,
        max: 10000,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, net, ground } = builder("diode-clipper", "Diode clipper");
  part("V1", "V", 120, 240, 0, {
    dc: "0",
    wave: "sin",
    amplitude: "2",
    frequency: "1k",
  });
  part("R1", "R", 340, 160);
  part("D1", "D", 540, 240, 90);
  part("D2", "D", 740, 240, 270);
  net("in", 120, 160, ["V1.p", "R1.a"]);
  net("out", 540, 160, ["R1.b", "D1.a", "D2.b"]);
  ground("G1", 120, 360, ["V1.n"]);
  ground("G2", 540, 360, ["D1.b"]);
  ground("G3", 740, 360, ["D2.a"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = { ...d.analysis, step: "2u", stop: "3m" };
  publish({
    group: "analog",
    category: "WAVESHAPING",
    description: "Give a sine wave a little attitude.",
    lesson:
      "The antiparallel diodes conduct on opposite half-cycles, rounding off the peaks. Raise the input amplitude to hear with your eyes how clipping changes a waveform.",
    accent: "rose",
    tunes: [
      {
        part: "V1",
        property: "amplitude",
        label: "Input amplitude",
        unit: "V",
        min: 0.1,
        max: 5,
      },
      {
        part: "R1",
        property: "value",
        label: "Series resistance",
        unit: "Ω",
        min: 100,
        max: 10000,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, net, ground } = builder(
    "bjt-amplifier",
    "Common-emitter amplifier",
  );
  part("VCC", "V", 100, 260, 0, { dc: "12", ac: "0" });
  part("VIN", "V", 120, 500, 0, {
    dc: "0",
    wave: "sin",
    amplitude: "5m",
    frequency: "1k",
  });
  part("CIN", "C", 300, 420, 0, { value: "1u" });
  part("R1", "R", 440, 260, 90, { value: "56k" });
  part("R2", "R", 440, 520, 90, { value: "12k" });
  part("RC", "R", 680, 260, 90, { value: "3.3k" });
  part("Q1", "QN", 660, 420);
  part("RE", "R", 680, 560, 90, { value: "1k" });
  part("CE", "C", 840, 560, 90, { value: "100u" });
  part("COUT", "C", 860, 360, 0, { value: "1u" });
  part("RL", "R", 1020, 480, 90, { value: "10k" });
  net("vcc", 440, 140, ["VCC.p", "R1.a", "RC.a"]);
  net("in", 120, 420, ["VIN.p", "CIN.a"]);
  net("base", 440, 420, ["CIN.b", "R1.b", "R2.a", "Q1.b"]);
  net("col", 680, 360, ["RC.b", "Q1.c", "COUT.a"]);
  net("emit", 680, 500, ["Q1.e", "RE.a", "CE.a"]);
  net("out", 1020, 360, ["COUT.b", "RL.a"]);
  ground("G1", 100, 340, ["VCC.n"]);
  ground("G2", 120, 600, ["VIN.n"]);
  ground("G3", 440, 620, ["R2.b"]);
  ground("G4", 680, 660, ["RE.b"]);
  ground("G5", 840, 660, ["CE.b"]);
  ground("G6", 1020, 600, ["RL.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = {
    ...d.analysis,
    mode: "ac",
    start: "10",
    end: "10meg",
    step: "2u",
    stop: "3m",
  };
  publish({
    group: "analog",
    category: "AMPLIFIERS",
    description: "A small signal, with a bigger voice.",
    lesson:
      "A biased NPN transistor turns a small base-voltage change into a larger, inverted collector-voltage change. Coupling capacitors block DC; the emitter bypass capacitor shapes low-frequency gain.",
    accent: "violet",
    tunes: [
      {
        part: "RC",
        property: "value",
        label: "Collector resistor",
        unit: "Ω",
        min: 1000,
        max: 4700,
      },
      {
        part: "CE",
        property: "value",
        label: "Bypass capacitor",
        unit: "F",
        min: 1e-6,
        max: 1e-3,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "active-filter",
    "Sallen–Key filter",
  );
  part("V1", "V", 100, 320, 0, {
    dc: "0",
    wave: "pulse",
    rise: "1u",
    fall: "1u",
    width: "10m",
    period: "20m",
  });
  part("R1", "R", 260, 220, 0, { value: "10k" });
  part("R2", "R", 460, 220, 0, { value: "10k" });
  part("C1", "C", 480, 80, 0, { value: "10n" });
  part("C2", "C", 580, 320, 90, { value: "10n" });
  part("E1", "OP", 720, 200);
  net("in", 100, 220, ["V1.p", "R1.a"]);
  const mid = net("mid", 360, 220, ["R1.b", "R2.a"]);
  wire(mid, "C1.a", [{ x: 360, y: 80 }]);
  net("sense", 580, 220, ["R2.b", "C2.a", "E1.plus"]);
  const out = net("out", 840, 200, ["E1.out"]);
  wire(out, "C1.b", [{ x: 840, y: 80 }]);
  // Unity-gain feedback, routed above the amplifier.
  wire(out, "E1.minus", [
    { x: 840, y: 120 },
    { x: 640, y: 120 },
    { x: 640, y: 180 },
  ]);
  ground("G1", 100, 420, ["V1.n"]);
  ground("G2", 580, 420, ["C2.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = {
    ...d.analysis,
    mode: "ac",
    start: "10",
    end: "1meg",
    step: "1u",
    stop: "1m",
  };
  publish({
    group: "analog",
    category: "ACTIVE FILTERS",
    description: "Two poles. One elegant response.",
    lesson:
      "A unity-gain buffer isolates this second-order low-pass network. Equal R and C values give Q = 0.5. The op-amp is an idealized finite-gain VCVS without supply rails or bandwidth limits.",
    accent: "teal",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "First resistance",
        unit: "Ω",
        min: 1000,
        max: 100000,
        log: true,
      },
      {
        part: "C2",
        property: "value",
        label: "Shunt capacitance",
        unit: "F",
        min: 1e-9,
        max: 1e-7,
        log: true,
      },
    ],
    document: d,
  });
}
const mosModels = {
  NMOD: ".model NMOD NMOS LEVEL=14 VTH0=0.4 U0=0.04 TOXE=2e-9",
  PMOD: ".model PMOD PMOS LEVEL=14 VTH0=-0.4 U0=0.02 TOXE=2e-9",
};
{
  const { d, part, net, ground, wire } = builder(
    "cmos-inverter",
    "CMOS inverter",
  );
  d.models = { ...d.models, ...mosModels };
  part("VDD", "V", 120, 240, 0, { dc: "1.8", ac: "0" });
  part("VIN", "V", 320, 360, 0, {
    dc: "0",
    wave: "pulse",
    high: "1.8",
    rise: "100p",
    fall: "100p",
    width: "5n",
    period: "10n",
  });
  part("M1", "MP", 560, 180, 0, { model: "PMOD", w: "2u", l: "100n" }, true);
  part("M2", "MN", 560, 380, 0, { model: "NMOD", w: "1u", l: "100n" });
  part("CL", "C", 760, 360, 90, { value: "10f" });
  net("vdd", 580, 80, ["VDD.p", "M1.s"]);
  wire("M1.s", "M1.b");
  wire("M2.s", "M2.b");
  const input = net("in", 460, 280, ["VIN.p"]);
  wire(input, "M1.g", [{ x: 460, y: 180 }]);
  wire(input, "M2.g", [{ x: 460, y: 380 }]);
  net("out", 760, 280, ["M1.d", "M2.d", "CL.a"]);
  ground("G1", 120, 340, ["VDD.n"]);
  ground("G2", 320, 460, ["VIN.n"]);
  ground("G3", 580, 460, ["M2.s"]);
  ground("G4", 760, 460, ["CL.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = { ...d.analysis, step: "10p", stop: "20n" };
  publish({
    group: "analog",
    category: "TRANSISTORS",
    description: "The little switch behind digital logic.",
    lesson:
      "The PMOS pulls the output high when the input is low; the NMOS pulls it low when the input is high. Add load capacitance to see slower edges and propagation delay. Uses inline BSIM4 models.",
    accent: "blue",
    tunes: [
      {
        part: "CL",
        property: "value",
        label: "Output load",
        unit: "F",
        min: 1e-15,
        max: 1e-12,
        log: true,
      },
      {
        part: "VIN",
        property: "width",
        label: "Pulse width",
        unit: "s",
        min: 1e-9,
        max: 8e-9,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "ring-oscillator",
    "CMOS ring oscillator",
  );
  d.models = { ...d.models, ...mosModels };
  part("VDD", "V", 40, 200, 0, { dc: "1.8", ac: "0" });
  ground("G0", 40, 280, ["VDD.n"]);
  const column = (i: number) => 220 + (i - 1) * 180;
  for (let i = 1; i <= 5; i++) {
    const x = column(i);
    part(
      `M${i}p`,
      "MP",
      x,
      180,
      0,
      { model: "PMOD", w: "2u", l: "100n" },
      true,
    );
    part(`M${i}n`, "MN", x, 380, 0, { model: "NMOD", w: "1u", l: "100n" });
    wire(`M${i}p.s`, `M${i}p.b`);
    wire(`M${i}n.s`, `M${i}n.b`);
    ground(`G${i}`, x + 20, 440, [`M${i}n.s`]);
  }
  net("vdd", column(1) + 20, 80, [
    "VDD.p",
    ...Array.from({ length: 5 }, (_, i) => `M${i + 1}p.s`),
  ]);
  for (let i = 1; i <= 5; i++) {
    const next = i === 5 ? 1 : i + 1,
      input = column(next) - 60;
    const id = net(
      `n${i}`,
      column(i) + 20,
      280,
      [`M${i}p.d`, `M${i}n.d`],
      i % 2 ? "0" : "1.8",
    );
    // The last stage returns to the first below the circuit.
    const around =
      i < 5
        ? []
        : [
            { x: column(5) + 100, y: 280 },
            { x: column(5) + 100, y: 500 },
            { x: input, y: 500 },
          ];
    wire(id, `M${next}p.g`, [
      ...around,
      { x: input, y: 280 },
      { x: input, y: 180 },
    ]);
    wire(id, `M${next}n.g`, [
      ...around,
      { x: input, y: i < 5 ? 280 : 380 },
      { x: input, y: 380 },
    ]);
  }
  d.probes = ["v(n1)", "v(n3)", "v(n5)"];
  d.analysis = { ...d.analysis, step: "1p", stop: "5n" };
  publish({
    group: "analog",
    category: "OSCILLATORS",
    description: "Five inverters. An endless conversation.",
    lesson:
      "An odd number of inverters cannot settle into a consistent logic state. Each stage adds delay, and a transition keeps traveling around the loop. Initial node voltages start the oscillation; inline BSIM4 models capture transistor capacitance.",
    accent: "violet",
    tunes: [
      {
        part: "VDD",
        property: "dc",
        label: "Supply voltage",
        unit: "V",
        min: 1.2,
        max: 2.4,
      },
      {
        part: "M1n",
        property: "w",
        label: "Stage 1 NMOS width",
        unit: "m",
        min: 0.5e-6,
        max: 3e-6,
      },
    ],
    document: d,
  });
}
{
  const { d, part, net, ground, wire } = builder(
    "comparator-oscillator",
    "Comparator relaxation oscillator",
  );
  part("VCC", "V", 100, 260, 0, { dc: "5", ac: "0" });
  part("R2", "R", 300, 180, 90, { value: "20k" });
  part("R3", "R", 300, 400, 90, { value: "20k" });
  part("R4", "R", 700, 480, 0, { value: "20k" });
  part("R1", "R", 740, 120, 0, { value: "6.8k" });
  part("C1", "C", 460, 200, 90, { value: "100p" });
  part("X1", "CMP", 620, 280);
  const supply = net("vcc", 100, 80, ["VCC.p"]);
  wire(supply, "R2.a", [{ x: 300, y: 80 }]);
  net("vcc", 620, 200, ["X1.vcc"]);
  const threshold = net("threshold", 300, 300, ["R2.b", "R3.a", "X1.plus"]);
  wire(threshold, "R4.a", [
    { x: 400, y: 300 },
    { x: 400, y: 480 },
  ]);
  const capacitor = net("cap", 460, 120, ["C1.a", "R1.a"], "0");
  wire(capacitor, "X1.minus", [
    { x: 540, y: 120 },
    { x: 540, y: 260 },
  ]);
  const output = net("out", 940, 280, ["X1.out"]);
  wire(output, "R1.b", [{ x: 940, y: 120 }]);
  wire(output, "R4.b", [{ x: 940, y: 480 }]);
  ground("G1", 100, 360, ["VCC.n"]);
  ground("G2", 300, 500, ["R3.b"]);
  ground("G3", 460, 260, ["C1.b"]);
  ground("G4", 620, 360, ["X1.vee"]);
  d.probes = ["v(out)", "v(cap)", "v(threshold)"];
  d.probeColors = {
    "v(out)": "#139b88",
    "v(cap)": "#5e83dc",
    "v(threshold)": "#dd9855",
  };
  d.probeAnchors = {
    "v(threshold)": {
      ref: threshold,
      wireId: d.wires.find((w) => w.from === threshold && w.to === "R4.a")!.id,
      position: 0.8,
    },
  };
  d.analysis = { ...d.analysis, step: "0.25n", stop: "10u" };
  publish({
    group: "analog",
    category: "OSCILLATORS",
    description: "A charging capacitor. A changing threshold.",
    lesson:
      "Positive feedback switches the threshold between about 1.67 V and 3.33 V. The timing capacitor charges and discharges through R₁ until the comparator flips. Increase R₁ or C₁ to slow the oscillation. This adapts the notebook's simplified comparator with a 5 ns output response; it is not a TI TLV3201 device model.",
    accent: "amber",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "Timing resistance",
        unit: "Ω",
        min: 3300,
        max: 10000,
        log: true,
      },
      {
        part: "C1",
        property: "value",
        label: "Timing capacitance",
        unit: "F",
        min: 47e-12,
        max: 220e-12,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "differential-pair",
    "Differential pair",
  );
  part("VIN", "V", 120, 340, 0, {
    dc: "0",
    wave: "sin",
    amplitude: "10m",
    frequency: "1k",
  });
  part("Q1", "QN", 300, 260);
  part("Q2", "QN", 500, 260, 180, {}, true);
  part("RC1", "R", 320, 120, 90, { value: "10k" });
  part("RC2", "R", 480, 120, 90, { value: "10k" });
  part("RT", "R", 400, 420, 90, { value: "10k" });
  part("VCC", "V", 740, 160, 0, { dc: "12", ac: "0" });
  part("VEE", "V", 740, 420, 0, { dc: "-12", ac: "0" });
  net("in", 180, 260, ["VIN.p", "Q1.b"]);
  for (const [label, x, end, resistor, transistor] of [
    ["outn", 320, 200, "RC1", "Q1"],
    ["outp", 480, 640, "RC2", "Q2"],
  ] as const) {
    const id = net(label, end, 200, []);
    wire(id, `${resistor}.b`, [{ x, y: 200 }]);
    wire(id, `${transistor}.c`, [{ x, y: 200 }]);
  }
  net("tail", 400, 340, ["Q1.e", "Q2.e", "RT.a"]);
  net("vcc", 400, 40, ["RC1.a", "RC2.a", "VCC.p"]);
  wire("RT.b", "VEE.p", [
    { x: 400, y: 500 },
    { x: 620, y: 500 },
    { x: 620, y: 360 },
    { x: 740, y: 360 },
  ]);
  ground("G1", 120, 420, ["VIN.n"]);
  ground("G2", 580, 280, ["Q2.b"]);
  ground("G3", 740, 240, ["VCC.n"]);
  ground("G4", 740, 500, ["VEE.n"]);
  d.probes = ["v(outn)", "v(outp)", "v(in)"];
  d.analysis = { ...d.analysis, step: "2u", stop: "3m" };
  publish({
    group: "analog",
    category: "AMPLIFIERS",
    description: "Two transistors share one current.",
    lesson:
      "The tail resistor sets a nearly constant current. A small input steers it from one transistor to the other, so the two outputs move in opposite directions. Raise the input above about 50 mV and one side takes all the current: the outputs flatten.",
    accent: "violet",
    tunes: [
      {
        part: "VIN",
        property: "amplitude",
        label: "Input amplitude",
        unit: "V",
        min: 1e-3,
        max: 0.2,
        log: true,
      },
      {
        part: "RT",
        property: "value",
        label: "Tail resistor",
        unit: "Ω",
        min: 5000,
        max: 50000,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "push-pull",
    "Push-pull output stage",
  );
  part("VCC", "V", 60, 180, 0, { dc: "5", ac: "0" });
  part("VEE", "V", 60, 380, 0, { dc: "-5", ac: "0" });
  part("VIN", "V", 240, 360, 0, {
    dc: "0",
    wave: "sin",
    amplitude: "2",
    frequency: "1k",
  });
  part("Q1", "QN", 460, 180);
  part("Q2", "QP", 460, 340, 0, {}, true);
  part("RL", "R", 620, 340, 90, { value: "100" });
  net("vcc", 60, 100, ["VCC.p"]);
  net("vee", 60, 300, ["VEE.p"]);
  net("vcc", 480, 100, ["Q1.c"]);
  net("vee", 480, 420, ["Q2.c"]);
  const input = net("in", 340, 260, ["VIN.p"]);
  wire(input, "Q1.b", [{ x: 340, y: 180 }]);
  wire(input, "Q2.b", [{ x: 340, y: 340 }]);
  net("out", 620, 260, ["Q1.e", "Q2.e", "RL.a"]);
  ground("G1", 60, 240, ["VCC.n"]);
  ground("G2", 60, 440, ["VEE.n"]);
  ground("G3", 240, 440, ["VIN.n"]);
  ground("G4", 620, 440, ["RL.b"]);
  d.probes = ["v(in)", "v(out)"];
  d.analysis = { ...d.analysis, step: "2u", stop: "3m" };
  publish({
    group: "analog",
    category: "AMPLIFIERS",
    description: "One transistor pushes, the other pulls.",
    lesson:
      "The NPN transistor drives the load in the positive half-cycle and the PNP in the negative one. Each needs about 0.7 V to turn on, so the output is flat near zero. This crossover distortion is worst for small signals: lower the input amplitude to see it.",
    accent: "rose",
    tunes: [
      {
        part: "VIN",
        property: "amplitude",
        label: "Input amplitude",
        unit: "V",
        min: 0.5,
        max: 4.5,
      },
      {
        part: "RL",
        property: "value",
        label: "Load resistance",
        unit: "Ω",
        min: 20,
        max: 1000,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "triangle-generator",
    "Triangle and square generator",
  );
  part("VCC", "V", 40, 180, 0, { dc: "5", ac: "0" });
  part("VREF", "V", 40, 400, 0, { dc: "2.5", ac: "0" });
  part("R1", "R", 260, 240, 0, { value: "10k" });
  part("C1", "C", 460, 140, 0, { value: "10n" });
  part("E1", "OP", 460, 260);
  part("R2", "R", 660, 260, 0, { value: "10k" });
  part("X1", "CMP", 860, 240, 0, { response: "100n" });
  part("R3", "R", 860, 380, 0, { value: "20k" });
  net("vcc", 40, 100, ["VCC.p"]);
  net("ref", 40, 320, ["VREF.p"]);
  const sum = net("sum", 360, 240, ["R1.b", "E1.minus"], "2.5");
  wire(sum, "C1.a", [{ x: 360, y: 140 }]);
  net("ref", 420, 340, ["E1.plus"]);
  const triangle = net("tri", 560, 260, ["E1.out", "R2.a"]);
  wire(triangle, "C1.b", [{ x: 560, y: 140 }]);
  const plus = net("plus", 740, 260, ["R2.b", "X1.plus"], "1");
  wire(plus, "R3.a", [{ x: 740, y: 380 }]);
  net("ref", 780, 220, ["X1.minus"]);
  net("vcc", 860, 160, ["X1.vcc"]);
  const square = net("sq", 980, 240, ["X1.out"]);
  wire(square, "R3.b", [{ x: 980, y: 380 }]);
  wire(square, "R1.a", [
    { x: 980, y: 460 },
    { x: 180, y: 460 },
    { x: 180, y: 240 },
  ]);
  ground("G1", 40, 240, ["VCC.n"]);
  ground("G2", 40, 460, ["VREF.n"]);
  ground("G3", 860, 300, ["X1.vee"]);
  d.probes = ["v(sq)", "v(tri)"];
  d.analysis = { ...d.analysis, step: "0.1u", stop: "2m" };
  publish({
    group: "analog",
    category: "OSCILLATORS",
    description: "An integrator and a comparator chase each other.",
    lesson:
      "The integrator turns the square wave into a straight ramp. When the ramp reaches a threshold, the comparator flips and the ramp turns around. R₂/R₃ sets the triangle amplitude, and R₁ and C₁ set the slope: the period is 4·R₁·C₁·R₂/R₃.",
    accent: "teal",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "Integrator resistor",
        unit: "Ω",
        min: 5000,
        max: 20000,
        log: true,
      },
      {
        part: "R2",
        property: "value",
        label: "Threshold resistor",
        unit: "Ω",
        min: 5000,
        max: 18000,
      },
    ],
    document: d,
  });
}
{
  const { d, part, net, ground } = builder("buck-converter", "Buck converter");
  part("VIN", "V", 100, 240, 0, { dc: "12", ac: "0" });
  part("S1", "SW", 280, 160, 270, { ron: "50m" });
  part("VG", "V", 280, 320, 0, {
    dc: "0",
    ac: "0",
    wave: "pulse",
    high: "5",
    rise: "10n",
    fall: "10n",
    width: "4.4u",
    period: "10u",
  });
  part("D1", "D", 440, 240, 270);
  part("L1", "L", 560, 160, 0, { value: "47u" });
  part("C1", "C", 680, 240, 90, { value: "22u" });
  part("RL", "R", 820, 240, 90, { value: "5" });
  net("vin", 100, 160, ["VIN.p", "S1.p"]);
  net("gate", 280, 240, ["S1.cp", "VG.p"]);
  net("sw", 440, 160, ["S1.n", "D1.b", "L1.a"]);
  net("out", 680, 160, ["L1.b", "C1.a", "RL.a"]);
  ground("G1", 100, 340, ["VIN.n"]);
  ground("G2", 280, 400, ["VG.n"]);
  ground("G3", 440, 340, ["D1.a"]);
  ground("G4", 680, 340, ["C1.b"]);
  ground("G5", 820, 340, ["RL.b"]);
  d.probes = ["v(out)", "i(l1)"];
  d.analysis = { ...d.analysis, step: "0.1u", stop: "1m" };
  publish({
    group: "analog",
    category: "POWER",
    description: "Switch fast, waste little, step down.",
    lesson:
      "The switch connects 12 V to the inductor for part of each cycle; the diode carries the current for the rest. The filter passes the average, so the output is close to the duty cycle times 12 V, less the diode drop. The start-up overshoot is the LC filter ringing.",
    accent: "amber",
    tunes: [
      {
        part: "VG",
        property: "width",
        label: "Switch on-time (of 10 µs)",
        unit: "s",
        min: 1e-6,
        max: 9e-6,
      },
      {
        part: "RL",
        property: "value",
        label: "Load resistance",
        unit: "Ω",
        min: 2,
        max: 50,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "edge-detector",
    "Edge detector",
  );
  part("V1", "V", 100, 260, 0, {
    dc: "0",
    wave: "pulse",
    high: "5",
    delay: "2u",
    rise: "10n",
    fall: "10n",
    width: "5u",
    period: "10u",
  });
  part("R1", "R", 320, 260, 0, { value: "1k" });
  part("C1", "C", 440, 340, 90, { value: "1n" });
  part("A1", "XOR", 580, 240);
  const input = net("in", 100, 160, ["V1.p"]);
  wire(input, "R1.a", [
    { x: 240, y: 160 },
    { x: 240, y: 260 },
  ]);
  wire(input, "A1.a", [
    { x: 500, y: 160 },
    { x: 500, y: 220 },
  ]);
  net("late", 440, 260, ["R1.b", "C1.a", "A1.b"]);
  net("edge", 720, 240, ["A1.y"]);
  ground("G1", 100, 340, ["V1.n"]);
  ground("G2", 440, 420, ["C1.b"]);
  d.probes = ["v(in)", "v(late)", "d(edge)"];
  d.analysis = { ...d.analysis, step: "20n", stop: "30u" };
  publish({
    group: "mixed",
    category: "LOGIC",
    description: "A gate that notices every change.",
    lesson:
      "The XOR gate compares the input with a delayed copy. They differ only while the capacitor catches up, so each edge gives one pulse. The pulse lasts until the capacitor crosses 2.5 V, half the logic supply: about 0.69·R₁·C₁.",
    accent: "blue",
    tunes: [
      {
        part: "R1",
        property: "value",
        label: "Delay resistor",
        unit: "Ω",
        min: 200,
        max: 4000,
        log: true,
      },
      {
        part: "A1",
        property: "delay",
        label: "Gate delay",
        unit: "s",
        min: 5e-9,
        max: 1e-6,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "counter-dac",
    "Counter and R-2R converter",
  );
  part("V1", "V", 60, 320, 0, {
    dc: "0",
    wave: "pulse",
    high: "5",
    delay: "1u",
    rise: "10n",
    fall: "10n",
    width: "1u",
    period: "2u",
  });
  const clock = net("clk", 60, 200, ["V1.p"]);
  for (const i of [0, 1, 2]) {
    const x = 220 + 220 * i,
      a = `A${i + 1}`;
    part(a, "DFF", x, 180);
    // Toggle on each clock: the inverted output returns to D.
    wire(`${a}.qn`, `${a}.d`, [
      { x: x + 60, y: 200 },
      { x: x + 60, y: 240 },
      { x: x - 60, y: 240 },
      { x: x - 60, y: 160 },
    ]);
    wire(i ? `A${i}.qn` : clock, `${a}.clk`);
    const bit = net(`q${i}`, x + 100, 160, [`${a}.q`]);
    part(`R${i + 1}`, "R", x + 100, 340, 90, { value: "20k" });
    wire(bit, `R${i + 1}.a`);
  }
  part("R4", "R", 420, 420, 0, { value: "10k" });
  part("R5", "R", 640, 420, 0, { value: "10k" });
  part("R6", "R", 320, 500, 90, { value: "20k" });
  part("C1", "C", 920, 500, 90, { value: "10p" });
  net("s0", 320, 420, ["R1.b", "R4.a", "R6.a"]);
  net("s1", 540, 420, ["R2.b", "R4.b", "R5.a"]);
  const dac = net("dac", 920, 420, ["C1.a", "R5.b"]);
  wire(dac, "R3.b", [{ x: 760, y: 420 }]);
  ground("G1", 60, 400, ["V1.n"]);
  ground("G2", 320, 560, ["R6.b"]);
  ground("G3", 920, 560, ["C1.b"]);
  d.probes = ["v(dac)", "d(q2)", "d(q1)", "d(q0)"];
  d.analysis = { ...d.analysis, step: "20n", stop: "36u" };
  publish({
    group: "mixed",
    category: "CONVERTERS",
    description: "Count in binary, climb in volts.",
    lesson:
      "Each flip-flop divides its clock by two, so together they count from 0 to 7. The resistor ladder weights the bits by one half, one quarter and one eighth of 5 V and adds them into a staircase. Its output resistance is 10 kΩ: a larger C₁ rounds the steps.",
    accent: "violet",
    tunes: [
      {
        part: "C1",
        property: "value",
        label: "Output capacitor",
        unit: "F",
        min: 1e-12,
        max: 3e-10,
        log: true,
      },
      {
        part: "R3",
        property: "value",
        label: "Resistor of the top bit",
        unit: "Ω",
        min: 10000,
        max: 40000,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "timer-555",
    "555-style timer",
  );
  part("R1", "R", 100, 120, 90, { value: "1k" });
  part("R2", "R", 100, 240, 90, { value: "10k" });
  part("C1", "C", 100, 380, 90, { value: "10n" });
  part("R3", "R", 280, 120, 90, { value: "5k" });
  part("R4", "R", 280, 250, 90, { value: "5k" });
  part("R5", "R", 280, 400, 90, { value: "5k" });
  part("X1", "CMP", 480, 200, 0, { response: "50n" });
  part("X2", "CMP", 620, 320, 0, { response: "50n" });
  part("A1", "NOR", 820, 220);
  part("A2", "NOR", 820, 340);
  part("RB", "R", 1020, 340, 0, { value: "1k" });
  part("Q1", "QN", 1140, 340);
  part("VCC", "V", 1140, 120, 0, { dc: "5", ac: "0" });
  net("vcc", 100, 60, ["R1.a", "R3.a"]);
  net("vcc", 1140, 60, ["VCC.p"]);
  net("vcc", 480, 140, ["X1.vcc"]);
  net("vcc", 620, 260, ["X2.vcc"]);
  net("upper", 280, 180, ["R3.b", "R4.a", "X1.minus"]);
  net("lower", 280, 340, ["R4.b", "R5.a", "X2.plus"]);
  net("dis", 100, 180, ["R1.b", "R2.a"]);
  const cap = net("cap", 100, 300, ["R2.b", "C1.a", "X2.minus"], "0");
  wire(cap, "X1.plus", [
    { x: 400, y: 300 },
    { x: 400, y: 220 },
  ]);
  wire("X1.out", "A1.a");
  wire("X2.out", "A2.b", [
    { x: 720, y: 320 },
    { x: 720, y: 360 },
  ]);
  // The two NOR gates hold the state: each output returns to the other gate.
  const out = net("out", 960, 220, ["A1.y"]);
  wire(out, "A2.a", [
    { x: 880, y: 220 },
    { x: 880, y: 260 },
    { x: 760, y: 260 },
    { x: 760, y: 320 },
  ]);
  const low = net("qn", 900, 340, ["A2.y", "RB.a"]);
  wire(low, "A1.b", [
    { x: 880, y: 340 },
    { x: 880, y: 280 },
    { x: 740, y: 280 },
    { x: 740, y: 240 },
  ]);
  wire("RB.b", "Q1.b");
  net("dis", 1160, 260, ["Q1.c"]);
  ground("G1", 280, 460, ["R5.b"]);
  ground("G2", 100, 460, ["C1.b"]);
  ground("G3", 480, 240, ["X1.vee"]);
  ground("G4", 620, 360, ["X2.vee"]);
  ground("G5", 1160, 400, ["Q1.e"]);
  ground("G6", 1140, 180, ["VCC.n"]);
  d.probes = ["v(cap)", "d(out)"];
  d.analysis = { ...d.analysis, step: "0.2u", stop: "1.5m" };
  publish({
    group: "mixed",
    category: "OSCILLATORS",
    description: "Open up the most famous timer chip.",
    lesson:
      "Two comparators watch the capacitor. Below 1.67 V they set the latch and it charges through R₁ and R₂; above 3.33 V they reset it, and the transistor discharges it through R₂. The period is about 0.69·(R₁ + 2·R₂)·C₁. The latch is two NOR gates.",
    accent: "amber",
    tunes: [
      {
        part: "R2",
        property: "value",
        label: "Timing resistor",
        unit: "Ω",
        min: 3000,
        max: 20000,
        log: true,
      },
      {
        part: "R1",
        property: "value",
        label: "Charging resistor",
        unit: "Ω",
        min: 1000,
        max: 20000,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "sigma-delta",
    "Sigma-delta modulator",
  );
  part("VIN", "V", 60, 340, 0, {
    dc: "2.5",
    wave: "sin",
    offset: "2.5",
    amplitude: "1.5",
    frequency: "1k",
  });
  part("R1", "R", 180, 240, 0, { value: "100k" });
  part("R2", "R", 400, 60, 0, { value: "100k" });
  part("C1", "C", 400, 160, 0, { value: "1n" });
  part("E1", "OP", 400, 260);
  part("VREF", "V", 360, 380, 0, { dc: "2.5", ac: "0" });
  part("A1", "DFF", 660, 280);
  part("VCK", "V", 560, 400, 0, {
    dc: "0",
    ac: "0",
    wave: "pulse",
    high: "5",
    rise: "10n",
    fall: "10n",
    width: "5u",
    period: "10u",
  });
  part("R3", "R", 940, 300, 0, { value: "10k" });
  part("C2", "C", 1060, 380, 90, { value: "10n" });
  net("in", 60, 240, ["VIN.p", "R1.a"]);
  const sum = net("sum", 280, 240, ["R1.b", "E1.minus"], "2.5");
  wire(sum, "C1.a", [{ x: 280, y: 160 }]);
  wire(sum, "R2.a", [{ x: 280, y: 60 }]);
  const ramp = net("ramp", 500, 260, ["E1.out", "A1.d"]);
  wire(ramp, "C1.b", [{ x: 500, y: 160 }]);
  wire("E1.plus", "VREF.p");
  net("clk", 560, 300, ["VCK.p", "A1.clk"]);
  wire("A1.q", "R2.b", [
    { x: 760, y: 260 },
    { x: 760, y: 60 },
  ]);
  net("bits", 780, 300, ["A1.qn", "R3.a"]);
  net("out", 1060, 300, ["R3.b", "C2.a"]);
  ground("G1", 60, 420, ["VIN.n"]);
  ground("G2", 360, 440, ["VREF.n"]);
  ground("G3", 560, 460, ["VCK.n"]);
  ground("G4", 1060, 460, ["C2.b"]);
  d.probes = ["v(in)", "v(out)", "d(bits)"];
  d.analysis = { ...d.analysis, step: "0.5u", stop: "2m" };
  publish({
    group: "mixed",
    category: "CONVERTERS",
    description: "A sine wave, told in ones and zeros.",
    lesson:
      "The integrator collects the difference between the input and the last output bit, and the flip-flop decides the next bit on each clock edge. The share of ones follows the input voltage, so a simple RC filter recovers the sine wave from the bit stream.",
    accent: "teal",
    tunes: [
      {
        part: "VIN",
        property: "amplitude",
        label: "Input amplitude",
        unit: "V",
        min: 0,
        max: 2.2,
      },
      {
        part: "C2",
        property: "value",
        label: "Filter capacitor",
        unit: "F",
        min: 1e-9,
        max: 3e-8,
        log: true,
      },
    ],
    document: d,
  });
}
{
  const { d, part, wire, net, ground } = builder(
    "flash-adc",
    "2-bit flash ADC",
  );
  part("VCC", "V", 60, 140, 0, { dc: "5", ac: "0" });
  part("VIN", "V", 60, 380, 0, {
    dc: "0",
    wave: "sin",
    offset: "2.5",
    amplitude: "2.4",
    frequency: "1k",
  });
  part("R1", "R", 220, 110, 90, { value: "1k" });
  part("R2", "R", 220, 210, 90, { value: "1k" });
  part("R3", "R", 220, 310, 90, { value: "1k" });
  part("R4", "R", 220, 410, 90, { value: "1k" });
  net("vcc", 220, 40, ["VCC.p", "R1.a"]);
  net("in", 60, 300, ["VIN.p"]);
  const input = net("in", 320, 120, []);
  for (const [i, x, y] of [
    [3, 420, 160],
    [2, 540, 260],
    [1, 660, 360],
  ]) {
    part(`X${i}`, "CMP", x, y + 20, 0, { response: "50n" });
    net(`t${i}`, 220, y, [`R${4 - i}.b`, `R${5 - i}.a`, `X${i}.minus`]);
    wire(input, `X${i}.plus`, [{ x: 320, y: y + 40 }]);
    net("vcc", x, y - 40, [`X${i}.vcc`]);
    ground(`G${i}`, x, y + 60, [`X${i}.vee`]);
  }
  part("A1", "NOT", 800, 340);
  part("A2", "AND", 920, 360);
  part("A3", "OR", 1060, 200);
  wire("X3.out", "A3.a");
  const high = net("b1", 1240, 280, ["X2.out"]);
  wire(high, "A1.a", [
    { x: 740, y: 280 },
    { x: 740, y: 340 },
  ]);
  wire("A1.y", "A2.a");
  wire("X1.out", "A2.b");
  wire("A2.y", "A3.b", [
    { x: 1000, y: 360 },
    { x: 1000, y: 220 },
  ]);
  net("b0", 1240, 200, ["A3.y"]);
  ground("G4", 60, 200, ["VCC.n"]);
  ground("G5", 60, 440, ["VIN.n"]);
  ground("G6", 220, 460, ["R4.b"]);
  d.probes = ["v(in)", "d(b1)", "d(b0)"];
  d.analysis = { ...d.analysis, step: "1u", stop: "2m" };
  publish({
    group: "mixed",
    category: "CONVERTERS",
    description: "Three comparators, one instant answer.",
    lesson:
      "Four equal resistors divide 5 V into steps of 1.25 V. Every comparator below the input switches on at once, and three gates turn their pattern into a 2-bit number. One more bit needs twice as many comparators. Change R₁ to make the steps unequal.",
    accent: "blue",
    tunes: [
      {
        part: "VIN",
        property: "amplitude",
        label: "Input amplitude",
        unit: "V",
        min: 0.2,
        max: 2.5,
      },
      {
        part: "R1",
        property: "value",
        label: "Top ladder resistor",
        unit: "Ω",
        min: 200,
        max: 5000,
        log: true,
      },
    ],
    document: d,
  });
}
export const GALLERY: Example[] = examples.map((e, i) => ({
  ...e,
  number: String(i + 1).padStart(2, "0"),
}));
