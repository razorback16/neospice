import { useEffect, useRef, useState } from "react";
import uPlot from "uplot";
import "uplot/dist/uPlot.min.css";
import { Download, Maximize2, Activity, Plus, X, Search } from "lucide-react";
import { engineering, type CircuitDocument } from "./model";
import {
  schematicSignals,
  signalColor,
  signalLabel,
  hasVoltageProbe,
  isLogic,
} from "./probes";
import type { Complex, DigitalTrace, RunResult } from "./simulation";
/** Height of one logic lane, in pixels. */
const LANE = 26;
const stateText = (state: string) => (state === "U" ? "X" : state);
/** The state of a digital node at each time; an entry holds until the next. */
export function sampleLogic(trace: DigitalTrace, times: number[]): string[] {
  let i = 0;
  return times.map((t) => {
    while (i + 1 < trace.time.length && trace.time[i + 1] <= t) i++;
    return trace.state[i] ?? "U";
  });
}
/** Adds the event times to the analog time points, in order and without repeats. */
export function mergeTimes(times: number[], traces: DigitalTrace[]): number[] {
  const last = times.at(-1) ?? 0;
  const events = traces
    .flatMap((t) => t.time)
    .filter((t) => t > times[0] && t < last)
    .sort((a, b) => a - b);
  if (!events.length) return times;
  const merged: number[] = [];
  let e = 0;
  for (const t of times) {
    while (e < events.length && events[e] <= t) {
      if (events[e] < t && events[e] !== merged.at(-1)) merged.push(events[e]);
      e++;
    }
    merged.push(t);
  }
  return merged;
}
/** Analog values on merged times: exact at solved points, linear between them. */
function onTimes(values: number[], from: number[], to: number[]): number[] {
  if (from === to) return values;
  let i = 0;
  return to.map((t) => {
    while (i + 1 < from.length && from[i + 1] <= t) i++;
    if (from[i] === t || i + 1 === from.length) return values[i];
    const f = (t - from[i]) / (from[i + 1] - from[i]);
    return values[i] + f * (values[i + 1] - values[i]);
  });
}
export function download(name: string, text: string, type = "text/plain") {
  const a = document.createElement("a");
  const url = URL.createObjectURL(new Blob([text], { type }));
  a.href = url;
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
export function Plot({
  output,
  probes,
  onProbes,
  theme,
  stale,
  doc,
  highlightedSignal,
  onHighlightSignal,
}: {
  output: RunResult | null;
  probes: string[];
  onProbes: (p: string[]) => void;
  theme: string;
  stale: boolean;
  doc: CircuitDocument;
  highlightedSignal: string | null;
  onHighlightSignal: (signal: string | null) => void;
}) {
  const host = useRef<HTMLDivElement>(null),
    chart = useRef<uPlot | null>(null);
  const [tab, setTab] = useState<"magnitude" | "phase">("magnitude"),
    [reset, setReset] = useState(0),
    [showSignals, setShowSignals] = useState(false),
    [signalSearch, setSignalSearch] = useState("");
  const picker = useRef<HTMLDivElement>(null);
  const addButton = useRef<HTMLButtonElement>(null);
  useEffect(() => {
    setShowSignals(false);
    setSignalSearch("");
  }, [doc.id]);
  useEffect(() => {
    if (!showSignals) return;
    picker.current
      ?.querySelector<HTMLInputElement>('input[type="search"]')
      ?.focus();
    const close = (event: PointerEvent) => {
      if (
        !picker.current?.contains(event.target as Node) &&
        !addButton.current?.contains(event.target as Node)
      )
        setShowSignals(false);
    };
    const escape = (event: KeyboardEvent) => {
      if (event.key === "Escape") {
        setShowSignals(false);
        addButton.current?.focus();
      }
    };
    document.addEventListener("pointerdown", close);
    document.addEventListener("keydown", escape);
    return () => {
      document.removeEventListener("pointerdown", close);
      document.removeEventListener("keydown", escape);
    };
  }, [showSignals]);
  const result = output?.result;
  // The currents inside the automatic digital-to-analog bridges are not shown.
  const maps = Object.fromEntries(
    Object.entries({ ...result?.voltages, ...result?.currents }).filter(
      ([key]) => !key.startsWith("i(auto_"),
    ),
  );
  const digital: Record<string, DigitalTrace> = Object.fromEntries(
    Object.entries(result?.digital ?? {}).map(([node, t]) => [`d(${node})`, t]),
  );
  const available = [...Object.keys(maps), ...Object.keys(digital)];
  const choices = doc.mode === "schematic" ? schematicSignals(doc) : available;
  const active = probes.filter((p) => available.includes(p));
  const solved = result?.time ?? result?.frequency ?? [];
  const lanes = active.filter(isLogic);
  const x = mergeTimes(
    solved,
    lanes.map((key) => digital[key]),
  );
  const states: Record<string, string[]> = Object.fromEntries(
    lanes.map((key) => [key, sampleLogic(digital[key], x)]),
  );
  const arrays = active.map((key) => {
    if (isLogic(key)) {
      const base = lanes.length - 1 - lanes.indexOf(key);
      return states[key].map(
        (s) => base + (s === "0" ? 0.14 : s === "1" ? 0.8 : 0.47),
      );
    }
    const values = maps[key];
    if (!Array.isArray(values)) return [];
    return onTimes(
      values.map((v) =>
        typeof v === "number"
          ? v
          : tab === "phase"
            ? (Math.atan2(v.imag, v.real) * 180) / Math.PI
            : 20 * Math.log10(Math.max(1e-30, Math.hypot(v.real, v.imag))),
      ),
      solved,
      x,
    );
  });
  useEffect(() => {
    if (
      !host.current ||
      !result ||
      output?.mode === "dc" ||
      !x.length ||
      !active.length
    )
      return;
    const container = host.current;
    const dark = theme === "dark";
    const ink = dark ? "#899b99" : "#82908e";
    const grid = dark ? "#273431" : "#e8edeb";
    const height = Math.max(90, (container.clientHeight || 220) - 30);
    // Logic lanes take the lower part of the plot, analog traces the rest.
    const analog = active.length > lanes.length;
    const share = !lanes.length
      ? 0
      : analog
        ? Math.min(0.5, (lanes.length * LANE) / Math.max(60, height - 58))
        : 1;
    const range = (_u: uPlot, min: number | null, max: number | null) => {
      if (min === null || max === null) return [0, 1] as [number, number];
      const [low, high] = uPlot.rangeNum(min, max, 0.1, true) as [
        number,
        number,
      ];
      return [high - (high - low) / (1 - share - (share ? 0.03 : 0)), high] as [
        number,
        number,
      ];
    };
    // Hide analog ticks that fall into the logic lanes.
    const inAnalogPart = (u: uPlot, splits: number[], scale: string) => {
      const { min = 0, max = 1 } = u.scales[scale];
      const floor = share ? min + (max - min) * (share + 0.02) : -Infinity;
      return splits.map((v) => (v >= floor ? v : null));
    };
    const laneNames = (u: uPlot) => {
      if (!lanes.length) return;
      const { ctx, bbox } = u,
        ratio = devicePixelRatio;
      ctx.save();
      ctx.font = `600 ${11 * ratio}px ui-monospace, monospace`;
      ctx.textAlign = "right";
      ctx.textBaseline = "middle";
      lanes.forEach((key, i) => {
        const y = u.valToPos(lanes.length - 1 - i + 0.47, "logic", true);
        ctx.fillStyle = signalColor(doc, key);
        ctx.fillText(
          signalLabel(key).slice(0, 9),
          bbox.left - 9 * ratio,
          y,
          62 * ratio,
        );
      });
      if (analog) {
        const y = u.valToPos(lanes.length, "logic", true);
        ctx.strokeStyle = grid;
        ctx.lineWidth = ratio;
        ctx.beginPath();
        ctx.moveTo(bbox.left, y);
        ctx.lineTo(bbox.left + bbox.width, y);
        ctx.stroke();
      }
      ctx.restore();
    };
    const unit = (key: string) => {
      const current = key.startsWith("i(") || key === "current";
      if (output?.mode !== "ac") return current ? "A" : "V";
      return tab === "phase" ? "°" : current ? "dBA" : "dBV";
    };
    const scaleOf = (key: string) =>
      isLogic(key) ? "logic" : key.startsWith("i(") ? "current" : "voltage";
    const tick = (v: number | null, u: string) =>
      v === null ? "" : engineering(v, u);
    const chartOptions: uPlot.Options = {
      width: container.clientWidth || 600,
      height,
      pxAlign: 0,
      padding: [16, 38, 0, 0],
      hooks: { draw: [laneNames] },
      legend: { show: true, live: true },
      cursor: { drag: { x: true, y: false, setScale: true } },
      scales: {
        x: { time: false, ...(result.frequency ? { distr: 3, log: 10 } : {}) },
        voltage: { auto: true, range },
        current: { auto: true, range },
        logic: { auto: false, range: [0, lanes.length / (share || 1)] },
      },
      series: [
        {
          label: result.frequency ? "Frequency" : "Time",
          value: (_u, v) => engineering(v, result.frequency ? "Hz" : "s"),
        },
        ...active.map((key) => ({
          label: signalLabel(key),
          stroke: signalColor(doc, key),
          width: 1.8,
          scale: scaleOf(key),
          points: { show: false },
          ...(isLogic(key)
            ? {
                paths: uPlot.paths.stepped!({ align: 1 }),
                value: (_u: uPlot, _v: number, _s: number, i: number | null) =>
                  i === null ? "—" : stateText(states[key][i]),
              }
            : {
                value: (_u: uPlot, v: number) => engineering(v, unit(key), 4),
              }),
        })),
      ],
      axes: [
        {
          stroke: ink,
          grid: { show: false },
          ticks: { show: true, stroke: grid },
          font: "13px ui-monospace, monospace",
          space: 74,
          values: (_u, values) =>
            values.map((v) => tick(v, result.frequency ? "Hz" : "s")),
          size: 38,
        },
        ...(["voltage", "current"] as const)
          .filter((scale) => active.some((k) => scaleOf(k) === scale))
          .map((scale, i) => ({
            scale,
            side: (i === 0 ? 3 : 1) as 3 | 1,
            stroke: ink,
            grid: { stroke: grid, width: 1 },
            ticks: { show: false },
            font: "13px ui-monospace, monospace",
            size: 72,
            space: 26,
            filter: (u: uPlot, splits: number[]) =>
              inAnalogPart(u, splits, scale),
            values: (_u: uPlot, values: number[]) =>
              values.map((v) => tick(v, unit(scale))),
          })),
        // Without an analog axis, leave room for the lane names.
        ...(analog
          ? []
          : [
              {
                scale: "logic",
                side: 3 as const,
                size: 72,
                grid: { show: false },
                ticks: { show: false },
                values: (_u: uPlot, values: number[]) => values.map(() => ""),
              },
            ]),
      ],
    };
    const u = new uPlot(chartOptions, [x, ...arrays], container);
    chart.current = u;
    const observer = new ResizeObserver(() => {
      u.setSize({
        width: container.clientWidth,
        height: Math.max(90, container.clientHeight - 30),
      });
    });
    observer.observe(container);
    return () => {
      observer.disconnect();
      u.destroy();
      chart.current = null;
    };
  }, [
    output,
    probes.join("|"),
    JSON.stringify(doc.probeColors),
    theme,
    tab,
    reset,
  ]);
  useEffect(() => {
    const index = highlightedSignal ? active.indexOf(highlightedSignal) : -1;
    chart.current?.setSeries(index < 0 ? null : index + 1, { focus: true });
  }, [highlightedSignal, output, probes.join("|")]);
  function csv() {
    if (!result) return;
    const keys = Object.keys(maps),
      logic = Object.keys(digital);
    if (output?.mode === "dc") {
      download(
        "operating-point.csv",
        "signal,value,unit\n" +
          [
            ...keys.map(
              (k) => `${k},${maps[k]},${k.startsWith("i(") ? "A" : "V"}`,
            ),
            ...logic.map((k) => `${k},${digital[k].state.at(-1)},logic`),
          ].join("\n"),
        "text/csv",
      );
      return;
    }
    const ac = !!result.frequency;
    const header = [
      ac ? "frequency_Hz" : "time_s",
      ...keys.flatMap((k) => (ac ? [`${k}_real`, `${k}_imag`] : [k])),
      ...logic,
    ];
    // Logic changes between two solved points get a row with empty analog cells.
    const all = mergeTimes(solved, Object.values(digital));
    const levels = logic.map((k) => sampleLogic(digital[k], all));
    let i = 0;
    const rows = all.map((value, row) => {
      const point = solved[i] === value ? i++ : undefined;
      return [
        value,
        ...keys.flatMap<string | number>((k) => {
          if (point === undefined) return ac ? ["", ""] : [""];
          const val = (maps[k] as (number | Complex)[])[point];
          return typeof val === "number" ? [val] : [val.real, val.imag];
        }),
        ...levels.map((states) => states[row]),
      ].join(",");
    });
    download(
      "simulation.csv",
      [header.join(","), ...rows].join("\n"),
      "text/csv",
    );
  }
  return (
    <section className="results" aria-label="Simulation results">
      <div className="results-heading">
        <div className="section-heading">
          <Activity size={15} />
          <span>{output?.mode === "dc" ? "Operating point" : "Waveforms"}</span>
          {stale && output && (
            <span className="badge warning">Out of date</span>
          )}
        </div>
        <div className="result-actions">
          {output?.mode === "ac" && (
            <div className="segmented">
              <button
                className={tab === "magnitude" ? "active" : ""}
                onClick={() => setTab("magnitude")}
              >
                Magnitude
              </button>
              <button
                className={tab === "phase" ? "active" : ""}
                onClick={() => setTab("phase")}
              >
                Phase
              </button>
            </div>
          )}
          <button
            ref={addButton}
            className="add-signal-button"
            aria-expanded={showSignals}
            onClick={() => {
              setShowSignals(!showSignals);
              setSignalSearch("");
            }}
          >
            <Plus size={14} /> Add signal
          </button>
          {output && (
            <>
              <button
                className="icon-button"
                title="Reset plot zoom"
                aria-label="Reset plot zoom"
                onClick={() => setReset(reset + 1)}
              >
                <Maximize2 size={15} />
              </button>
              <button
                className="icon-button"
                title="Export results as CSV"
                aria-label="Export results as CSV"
                onClick={csv}
              >
                <Download size={15} />
              </button>
            </>
          )}
        </div>
      </div>
      {probes.length > 0 && (
        <div className="trace-chips" aria-label="Plotted signals">
          {probes.map((signal) => (
            <div
              key={signal}
              data-trace={signal}
              className={`trace-chip ${highlightedSignal === signal ? "highlighted" : ""}`}
              style={{ color: signalColor(doc, signal) }}
              onPointerEnter={() => onHighlightSignal(signal)}
              onPointerLeave={() => onHighlightSignal(null)}
            >
              <button
                className="trace-name"
                onFocus={() => onHighlightSignal(signal)}
                onBlur={() => onHighlightSignal(null)}
                onClick={() =>
                  onHighlightSignal(
                    highlightedSignal === signal ? null : signal,
                  )
                }
                title={
                  available.includes(signal)
                    ? signalLabel(signal)
                    : "Run to see this signal"
                }
              >
                <i />
                {signalLabel(signal)}
                {!available.includes(signal) && (
                  <span className="trace-pending">Ready to plot</span>
                )}
              </button>
              <button
                className="trace-remove"
                aria-label={`Remove ${signalLabel(signal)}`}
                title={`Remove ${signalLabel(signal)}`}
                onClick={() => onProbes(probes.filter((p) => p !== signal))}
              >
                <X size={12} />
              </button>
            </div>
          ))}
        </div>
      )}
      {showSignals && (
        <div
          className="signal-picker"
          ref={picker}
          role="dialog"
          aria-label="Add signal"
        >
          <label className="signal-search">
            <Search size={14} />
            <input
              type="search"
              aria-label="Find a signal"
              placeholder="Find a signal…"
              value={signalSearch}
              onChange={(e) => setSignalSearch(e.target.value)}
            />
          </label>
          <div className="signal-options">
            {choices
              .filter((key) =>
                `${signalLabel(key)} ${key}`
                  .toLowerCase()
                  .includes(signalSearch.toLowerCase()),
              )
              .map((key) => (
                <label
                  key={key}
                  className={
                    hasVoltageProbe(doc, key) ? "signal-already-added" : ""
                  }
                >
                  <input
                    disabled={hasVoltageProbe(doc, key)}
                    type="checkbox"
                    checked={probes.includes(key)}
                    onChange={() =>
                      onProbes(
                        probes.includes(key)
                          ? probes.filter((p) => p !== key)
                          : [...probes, key],
                      )
                    }
                  />
                  <span>{signalLabel(key)}</span>
                  <small>
                    {isLogic(key)
                      ? "Logic"
                      : key.startsWith("v(")
                        ? "Voltage"
                        : "Current"}
                  </small>
                </label>
              ))}
            {!choices.length && (
              <p className="quiet small">
                {doc.mode === "netlist"
                  ? "Run the netlist to discover its signals."
                  : "Connect a circuit to see its signals."}
              </p>
            )}
          </div>
          {doc.mode === "schematic" && (
            <p className="signal-picker-tip">
              Or hover a wire to plot voltage or insert a current probe.
            </p>
          )}
        </div>
      )}
      {!output ? (
        <div className="plot-empty">
          <Activity size={30} />
          <strong>A circuit is only the beginning.</strong>
          <span>Run a simulation to see what happens.</span>
        </div>
      ) : output.mode === "dc" ? (
        <div className="dc-table">
          <table>
            <thead>
              <tr>
                <th>Signal</th>
                <th>Value</th>
              </tr>
            </thead>
            <tbody>
              {available.map((key) => (
                <tr key={key}>
                  <td>
                    <i style={{ background: signalColor(doc, key) }} />
                    {signalLabel(key)}
                  </td>
                  <td>
                    {isLogic(key)
                      ? `Logic ${stateText(digital[key].state.at(-1) ?? "U")}`
                      : engineering(
                          maps[key] as number,
                          key.startsWith("i(") ? "A" : "V",
                          6,
                        )}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      ) : (
        <>
          {active.length === 0 && (
            <div className="plot-empty">
              {output.mode === "ac" && probes.some(isLogic)
                ? "Logic states have no frequency response. Add a voltage or current, or run a transient."
                : "Click a wire or choose “Add signal” to see its waveform."}
            </div>
          )}
          <div
            className="plot-host"
            ref={host}
            style={{ display: active.length ? "block" : "none" }}
          />
        </>
      )}
      <div className="results-footer">
        <span>
          {output
            ? output.mode === "dc"
              ? "DC operating point"
              : `${solved.length.toLocaleString()} samples · ${output.mode === "ac" ? "Frequency domain" : "Time domain"}`
            : "DC · AC · Transient"}
        </span>
        <span>
          {output
            ? `${(output.result.status.elapsedSeconds * 1000).toFixed(2)} ms solve time`
            : "Powered by neospice / WebAssembly"}
        </span>
      </div>
    </section>
  );
}
