import { GALLERY } from "./gallery";
import {
  blankDocument,
  LOGIC_SUPPLY,
  parseValue,
  type CircuitDocument,
} from "./model";
import { reconcileProbes } from "./probes";

/** Fill in the probe bookkeeping that the first edit of a circuit would add. */
const settled = (doc: CircuitDocument) => reconcileProbes(doc, doc);
export const sameDocument = (a: CircuitDocument, b: CircuitDocument) =>
  JSON.stringify(settled(a)) === JSON.stringify(settled(b));

// "10k" and "10000" are the same value.
const value = (text: string) => {
  try {
    return String(parseValue(text));
  } catch {
    return text;
  }
};
const values = (record: object) =>
  Object.fromEntries(
    Object.entries(record).map(([key, v]) => [
      key,
      typeof v === "string" ? value(v) : v,
    ]),
  );
const sortKeys = (_: string, v: unknown) =>
  v && typeof v === "object" && !Array.isArray(v)
    ? Object.fromEntries(
        Object.entries(v).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0)),
      )
    : v;
/** Everything that makes up a circuit, without its id. */
function content(doc: CircuitDocument) {
  const { id: _, ...rest } = settled(doc);
  return JSON.stringify(
    {
      ...rest,
      components: rest.components.map((c) => ({
        ...c,
        flip: c.flip || undefined,
        props: values(c.props),
      })),
      analysis: values(rest.analysis),
      logicSupply: value(rest.logicSupply ?? LOGIC_SUPPLY),
    },
    sortKeys,
  );
}
const originals = new Map<string, string>();
function original(exampleId: string | undefined) {
  const key = exampleId ?? "";
  if (!originals.has(key)) {
    const source = exampleId
      ? GALLERY.find((e) => e.id === exampleId)?.document
      : blankDocument();
    originals.set(key, source ? content(source) : "");
  }
  return originals.get(key);
}
/** Whether a circuit differs from the example, or the blank circuit, it began as. */
export const isChanged = (doc: CircuitDocument) =>
  content(doc) !== original(doc.exampleId);
