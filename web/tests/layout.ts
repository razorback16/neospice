// Finds drawing faults that make a schematic hard or misleading to read.
import { PARTS, pinPosition, type CircuitDocument } from "../src/model";
import { connectivity } from "../src/netlist";
import {
  bodyBox,
  fittedMarkerScale,
  labelBox,
  netLabelBox,
  overlaps,
  segmentBox,
  segments,
  tagBox,
  type Box,
} from "../src/layout";
import { probePosition, signalLabel } from "../src/probes";
export function layoutProblems(doc: CircuitDocument): string[] {
  const problems: string[] = [];
  const nets = connectivity(doc);
  const wires = doc.wires.flatMap((w) =>
    segments(doc, w.id).map((s) => ({
      net: nets.byEndpoint.get(w.from)!,
      s,
      box: segmentBox(s),
    })),
  );
  const at = (b: Box) => `(${Math.round(b.x)}, ${Math.round(b.y)})`;
  // Two nets on one line look connected.
  wires.forEach((a, i) =>
    wires.slice(i + 1).forEach((b) => {
      if (a.net === b.net) return;
      const vertical = (s: typeof a.s) => s.a.x === s.b.x;
      if (vertical(a.s) !== vertical(b.s)) return;
      if (overlaps(segmentBox(a.s, 1), segmentBox(b.s, 1)))
        problems.push(`wires of ${a.net} and ${b.net} overlap at ${at(a.box)}`);
    }),
  );
  // A pin that touches a wire of another net looks connected.
  for (const c of doc.components)
    for (const pin of PARTS[c.kind].pins) {
      const p = pinPosition(c, pin.id),
        net = nets.byEndpoint.get(`${c.id}.${pin.id}`);
      for (const w of wires)
        if (
          w.net !== net &&
          overlaps({ x: p.x - 3, y: p.y - 3, w: 6, h: 6 }, segmentBox(w.s, 1))
        )
          problems.push(`${c.id}.${pin.id} touches a wire of ${w.net}`);
    }
  const bodies = doc.components.map((c) => ({ id: c.id, box: bodyBox(c) }));
  const labels = [
    ...doc.components.map((c) => ({ id: `label ${c.id}`, box: labelBox(c) })),
    ...doc.junctions.map((j) => ({
      id: `label ${j.label ?? j.id}`,
      box: netLabelBox(j),
    })),
    ...doc.probes
      .filter((p) => doc.probeAnchors?.[p])
      .map((p) => ({
        id: `probe ${p}`,
        box: tagBox(
          probePosition(doc, doc.probeAnchors![p]),
          signalLabel(p),
          fittedMarkerScale(doc),
        ),
      })),
  ].filter((l): l is { id: string; box: Box } => !!l.box);
  const solid = [...bodies, ...labels];
  solid.forEach((a, i) =>
    solid.slice(i + 1).forEach((b) => {
      // The name of a comparator stands in the empty corner of its triangle.
      const own = b.id === `label ${a.id}`;
      if (own && doc.components.find((c) => c.id === a.id)?.kind === "CMP")
        return;
      if (overlaps(a.box, b.box))
        problems.push(`${a.id} overlaps ${b.id} at ${at(a.box)}`);
    }),
  );
  for (const { id, box } of labels.filter((l) => l.id.startsWith("label")))
    for (const c of doc.components)
      for (const pin of PARTS[c.kind].pins) {
        const p = pinPosition(c, pin.id);
        if (overlaps(box, { x: p.x - 3, y: p.y - 3, w: 6, h: 6 }))
          problems.push(`${id} covers ${c.id}.${pin.id}`);
      }
  for (const { id, box } of solid) {
    // A probe tag may cover a wire: it has an opaque background.
    if (id.startsWith("probe")) continue;
    const inner = { x: box.x + 2, y: box.y + 2, w: box.w - 4, h: box.h - 4 };
    for (const w of wires)
      if (overlaps(inner, segmentBox(w.s, 0.5)))
        problems.push(`a wire of ${w.net} crosses ${id} at ${at(box)}`);
  }
  return [...new Set(problems)];
}
