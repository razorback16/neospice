// Geometry shared by the canvas, probe placement and the gallery layout check.
import {
  PARTS,
  endpoint,
  engineering,
  parseValue,
  pinPosition,
  wirePoints,
  type CircuitDocument,
  type Component,
  type Kind,
  type Point,
} from "./model";
export type Box = { x: number; y: number; w: number; h: number };
export type Segment = { a: Point; b: Point };
/** Half width and height of each symbol body, without its pin leads. */
const BODY: Record<Kind, [number, number]> = {
  R: [25, 10],
  C: [8, 17],
  L: [26, 17],
  V: [23, 23],
  I: [23, 23],
  D: [16, 17],
  QN: [20, 30],
  QP: [20, 30],
  MN: [20, 24],
  MP: [20, 24],
  OP: [28, 30],
  CMP: [28, 30],
  SW: [14, 20],
  NOT: [20, 18],
  AND: [29, 27],
  NAND: [30, 27],
  OR: [29, 27],
  NOR: [30, 27],
  XOR: [29, 27],
  DFF: [36, 32],
  G: [16, 13],
};
export const overlaps = (a: Box, b: Box) =>
  a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
export function bodyBox(c: Component): Box {
  let [w, h] = BODY[c.kind];
  if (c.rotation % 180) [w, h] = [h, w];
  return c.kind === "G"
    ? { x: c.x - w, y: c.y + 6, w: 2 * w, h: 22 }
    : { x: c.x - w, y: c.y - h, w: 2 * w, h: 2 * h };
}
const quantity = (value: string, unit: string) => {
  try {
    return engineering(parseValue(value), unit, 4);
  } catch {
    return `${value} ${unit}`.trim();
  }
};
/** The second line of a part's label. */
export function valueText(c: Component): string {
  const p = c.props,
    unit = PARTS[c.kind].unit;
  if (c.kind === "V" || c.kind === "I") {
    if (p.wave === "sin")
      return `${quantity(p.amplitude, unit)} ${quantity(p.frequency, "Hz")}`;
    if (p.wave === "pulse")
      return `${quantity(p.low, "")} to ${quantity(p.high, unit)}`;
    return quantity(p.dc, unit);
  }
  if (c.kind === "OP") return `gain ${p.value}`;
  if (["R", "C", "L"].includes(c.kind)) return quantity(p.value, unit);
  return p.model?.endsWith("_GENERIC") ? "" : (p.model ?? "");
}
export type Label = {
  x: number;
  y: number;
  anchor: "start" | "middle";
  name: string;
  value: string;
};
/** Name at y, value 15 units below it. */
export function labelFor(c: Component): Label {
  const name = c.id,
    value = valueText(c),
    body = bodyBox(c),
    top = body.y - (value ? 22 : 7);
  const at = (x: number, y: number, anchor: Label["anchor"]): Label => ({
    x,
    y,
    anchor,
    name,
    value,
  });
  // Parts with leads on the top edge carry the label at the right of the body.
  if (c.kind === "DFF") return at(c.x + 7, c.y - 38, "start");
  if (c.kind === "CMP") return at(c.x + 9, c.y - 24, "start");
  if (["MN", "MP"].includes(c.kind) && c.rotation === 0)
    return at(c.x + 47, c.y - 4, "start");
  // A rotated switch has its control below; a turned transistor has its base
  // at the right.
  if (c.kind === "SW" && c.rotation % 180) return at(c.x, top, "middle");
  if (["QN", "QP"].includes(c.kind) && pinPosition(c, "b").x > c.x)
    return at(body.x + body.w + 5, c.y - (value ? 27 : 12), "start");
  const vertical = PARTS[c.kind].pins.filter((pin) =>
    c.rotation % 180 ? pin.x : pin.y && !pin.x,
  );
  if (vertical.length || ["QN", "QP", "MN", "MP"].includes(c.kind))
    return at(body.x + body.w + 9, c.y - 2, "start");
  return at(c.x, top, "middle");
}
const CHARACTER = 7.4;
export function labelBox(c: Component): Box | null {
  if (c.kind === "G") return null;
  const l = labelFor(c);
  const w = Math.max(l.name.length * 7.9, l.value.length * CHARACTER);
  return {
    x: l.anchor === "middle" ? l.x - w / 2 : l.x,
    y: l.y - 11,
    w,
    h: l.value ? 29 : 14,
  };
}
export function netLabelBox(j: Point & { label?: string }): Box | null {
  return j.label
    ? { x: j.x + 6, y: j.y - 20, w: j.label.length * 7.9, h: 13 }
    : null;
}
export const tagWidth = (label: string) => Math.max(54, label.length * 7 + 16);
/** A voltage or logic probe drawn above its contact point. */
export function tagBox(p: Point, label: string, scale = 1.15): Box {
  const w = tagWidth(label) * scale;
  return { x: p.x - w / 2, y: p.y - 41 * scale, w, h: 27 * scale };
}
export function segments(doc: CircuitDocument, wireId: string): Segment[] {
  const wire = doc.wires.find((w) => w.id === wireId)!;
  const points = wirePoints(doc, wire);
  return points
    .slice(1)
    .map((b, i) => ({ a: points[i], b }))
    .filter(({ a, b }) => a.x !== b.x || a.y !== b.y);
}
export function segmentBox({ a, b }: Segment, margin = 0): Box {
  return {
    x: Math.min(a.x, b.x) - margin,
    y: Math.min(a.y, b.y) - margin,
    w: Math.abs(a.x - b.x) + 2 * margin,
    h: Math.abs(a.y - b.y) + 2 * margin,
  };
}
/** Points where three or more wire directions of one net meet. */
export function connectionDots(
  doc: CircuitDocument,
  netOf: (ref: string) => string | undefined,
): Point[] {
  const byNet = new Map<string, Segment[]>();
  for (const w of doc.wires) {
    const net = netOf(w.from);
    if (net)
      byNet.set(net, [...(byNet.get(net) ?? []), ...segments(doc, w.id)]);
  }
  const dots: Point[] = [];
  for (const list of byNet.values()) {
    const seen = new Set<string>();
    for (const p of list.flatMap((s) => [s.a, s.b])) {
      const key = `${p.x},${p.y}`;
      if (seen.has(key)) continue;
      seen.add(key);
      const directions = new Set<string>();
      for (const { a, b } of list) {
        const box = segmentBox({ a, b });
        if (
          p.x < box.x ||
          p.x > box.x + box.w ||
          p.y < box.y ||
          p.y > box.y + box.h
        )
          continue;
        for (const end of [a, b]) {
          if (end.x < p.x) directions.add("left");
          if (end.x > p.x) directions.add("right");
          if (end.y < p.y) directions.add("up");
          if (end.y > p.y) directions.add("down");
        }
      }
      if (directions.size > 2) dots.push(p);
    }
  }
  return dots;
}
/** Probe tags keep their size on the screen, so they grow in a small view. */
export const markerScaleFor = (scale: number) =>
  Math.max(1, Math.min(3, 0.9 / scale));
/** The tag scale when the whole circuit fits a typical desktop canvas. */
export function fittedMarkerScale(doc: CircuitDocument) {
  const box = contentBox(doc);
  return box ? markerScaleFor(Math.min(850 / box.w, 255 / box.h)) : 1;
}
/** Everything that is drawn, including labels. */
export function contentBox(doc: CircuitDocument): Box | null {
  const boxes: Box[] = [];
  for (const c of doc.components) {
    boxes.push(bodyBox(c));
    const label = labelBox(c);
    if (label) boxes.push(label);
    for (const pin of PARTS[c.kind].pins)
      boxes.push({ ...endpoint(doc, `${c.id}.${pin.id}`), w: 0, h: 0 });
  }
  for (const j of doc.junctions)
    boxes.push(netLabelBox(j) ?? { x: j.x, y: j.y, w: 0, h: 0 });
  for (const w of doc.wires)
    try {
      boxes.push(...segments(doc, w.id).map((s) => segmentBox(s)));
    } catch {
      // A wire without both ends is not drawn.
    }
  if (!boxes.length) return null;
  const x = Math.min(...boxes.map((b) => b.x)),
    y = Math.min(...boxes.map((b) => b.y));
  return {
    x,
    y,
    w: Math.max(...boxes.map((b) => b.x + b.w)) - x,
    h: Math.max(...boxes.map((b) => b.y + b.h)) - y,
  };
}
/**
 * Bends for a new wire. The direct route is kept unless it would lie on a wire
 * of another net, touch another terminal or cross a symbol.
 */
export function routeWire(
  doc: CircuitDocument,
  from: string,
  to: string,
  netOf: (ref: string) => string | undefined,
): Point[] {
  const a = endpoint(doc, from),
    b = endpoint(doc, to);
  const own = new Set([netOf(from), netOf(to)]);
  const wires = doc.wires
    .filter((w) => !own.has(netOf(w.from)))
    .flatMap((w) => segments(doc, w.id));
  const bodies = doc.components.map(bodyBox);
  const terminals = [
    ...doc.components.flatMap((c) =>
      PARTS[c.kind].pins.map((pin) => `${c.id}.${pin.id}`),
    ),
    ...doc.junctions.map((j) => j.id),
  ]
    .filter((ref) => ref !== from && ref !== to)
    .map((ref) => endpoint(doc, ref));
  const vertical = (s: Segment) => s.a.x === s.b.x;
  const cost = (bends: Point[]) => {
    const points = wirePoints(doc, { id: "", from, to, bends });
    let total = 0.5 * points.length;
    for (let i = 1; i < points.length; i++) {
      const s = { a: points[i - 1], b: points[i] },
        line = segmentBox(s, 1);
      total += (Math.abs(s.a.x - s.b.x) + Math.abs(s.a.y - s.b.y)) / 100;
      for (const box of bodies) if (overlaps(line, box)) total += 100;
      for (const p of terminals)
        if (overlaps(line, { x: p.x - 3, y: p.y - 3, w: 6, h: 6 }))
          total += 100;
      for (const w of wires)
        if (overlaps(line, segmentBox(w, 1)))
          total += vertical(s) === vertical(w) ? 100 : 3;
    }
    return total;
  };
  const between = (p: number, q: number) => {
    const first = 20 * Math.ceil((Math.min(p, q) - 100) / 20);
    const count = Math.floor((Math.max(p, q) + 100 - first) / 20) + 1;
    return Array.from(
      { length: Math.min(count, 200) },
      (_, i) => first + 20 * i,
    );
  };
  const candidates: Point[][] = [
    [],
    [{ x: a.x, y: b.y }],
    ...between(a.x, b.x).map((x) => [
      { x, y: a.y },
      { x, y: b.y },
    ]),
    ...between(a.y, b.y).map((y) => [
      { x: a.x, y },
      { x: b.x, y },
    ]),
  ];
  let best = candidates[0],
    lowest = cost(best);
  if (lowest < 100) return best;
  for (const bends of candidates.slice(1)) {
    const value = cost(bends);
    if (value < lowest) {
      best = bends;
      lowest = value;
    }
  }
  return best;
}
