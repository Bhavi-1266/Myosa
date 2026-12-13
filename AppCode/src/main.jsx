import React, { useEffect, useMemo, useState } from "react";
import { createRoot } from "react-dom/client";
import Access from "./Access";
import { auth } from "./database";
import { onAuthStateChanged, signOut } from "@firebase/auth";
const Trace = React.lazy(() => import("./Trace"));
import { demo, parseSamples, duration, downloadSamples } from "./telemetry";
import { useIndex, useValue, writeFlag } from "./live";
import deviceImage from "../../Device image.png";
import "./style.css";

function Device({ live }) {
  const connected = useValue(live && ".info/connected");
  const steps = useValue(live && "StepDetect");
  const buzzer = useValue(live && "FindMy");
  const [pending, setPending] = useState(false);
  const [message, setMessage] = useState("");
  async function command(name, value) {
    setPending(true);
    setMessage("");
    try {
      await writeFlag(name, value);
      setMessage("Command saved to Firebase.");
    } catch (error) {
      setMessage(error.message);
    } finally {
      setPending(false);
    }
  }
  const ready = live && connected.value && !pending;
  return (
    <aside className="panel device">
      <div className="device-photo">
        <img src={deviceImage} alt="MYOSA prototype strapped to the wrist" />
      </div>
      <div className="pad">
        <small>HARDWARE</small>
        <h2>Wearable monitor</h2>
        <dl>
          <div>
            <dt>Controller</dt>
            <dd>ESP32</dd>
          </div>
          <div>
            <dt>Motion sensor</dt>
            <dd>MPU6050</dd>
          </div>
          <div>
            <dt>Data source</dt>
            <dd>{live ? "Firebase" : "Simulation"}</dd>
          </div>
        </dl>
        <h3>Device controls</h3>
        <button
          disabled={
            !ready || buzzer.value === undefined || buzzer.value === true
          }
          onClick={() => command("FindMy", true)}
        >
          {buzzer.value ? "Buzzer requested" : "Locate device"}
        </button>
        <button
          disabled={!ready || steps.value === undefined}
          onClick={() => command("StepDetect", !steps.value)}
        >
          {steps.value ? "Disable" : "Enable"} step counting
        </button>
        <p className="hint" role="status">
          {message ||
            steps.error ||
            buzzer.error ||
            (live
              ? "Commands target the connected wearable."
              : "Switch to Firebase to control the wearable.")}
        </p>
      </div>
    </aside>
  );
}

function Distribution({ points }) {
  const bins = useMemo(() => {
    const counts = [0, 0, 0, 0];
    for (const { y } of points)
      counts[y < 0.9 ? 0 : y < 1.1 ? 1 : y < 1.5 ? 2 : 3]++;
    return counts;
  }, [points]);
  return (
    <section className="panel pad">
      <small>AMPLITUDE PROFILE</small>
      <h2>Sample distribution</h2>
      <div className="bands">
        {["< 0.9 g", "0.9–<1.1 g", "1.1–<1.5 g", "≥ 1.5 g"].map((label, i) => {
          const percent = points.length ? (100 * bins[i]) / points.length : 0;
          return (
            <div key={label}>
              <span>{label}</span>
              <div className="track">
                <i style={{ width: percent + "%" }} />
              </div>
              <b>{percent.toFixed(1)}%</b>
            </div>
          );
        })}
      </div>
    </section>
  );
}

function Monitor({ live }) {
  const index = useIndex(live);
  const ids = live ? index.ids : Object.keys(demo);
  const [picked, pick] = useState("");
  const id = ids.includes(picked) ? picked : ids[0];
  const record = useValue(live && id && "DataCollection/" + id);
  const session = live ? record.value : demo[id];
  const points = useMemo(
    () => parseSamples(session?.sensorData),
    [session?.sensorData],
  );
  const [windowSize, setWindowSize] = useState(15);
  const origin = points[0]?.x ?? 0;
  const end = points.at(-1)?.x ?? 0;
  const [cursor, setCursor] = useState(null);
  const minimumEnd = Math.min(origin + windowSize * 1000, end);
  const viewEnd =
    cursor === null ? end : Math.max(minimumEnd, Math.min(end, cursor));
  const visible = useMemo(
    () =>
      windowSize
        ? points.filter(
            (p) => p.x >= viewEnd - windowSize * 1000 && p.x <= viewEnd,
          )
        : points,
    [points, viewEnd, windowSize],
  );
  const peak = useMemo(
    () => points.reduce((max, p) => Math.max(max, p.y), 0),
    [points],
  );
  const [now, tick] = useState(Date.now);
  useEffect(() => {
    if (!live) return;
    const timer = setInterval(() => tick(Date.now()), 1000);
    return () => clearInterval(timer);
  }, [live]);
  const lastUpload = session?.lastUpload;
  const status = !live
    ? "Demo recording"
    : !lastUpload
      ? "Upload time unknown"
      : now - lastUpload < 15000
        ? "Receiving uploads"
        : "No recent uploads";
  const empty =
    index.error ||
    record.error ||
    (!index.loaded || (id && record.value === undefined)
      ? "Connecting to Firebase…"
      : "No samples available.");
  const metrics = [
    ["Steps", session?.stepCount?.toLocaleString() ?? "—", "Device counter"],
    ["Samples", points.length.toLocaleString(), "Accelerometer readings"],
    [
      "Duration",
      points.length ? duration(end - origin) : "—",
      "Minutes : seconds",
    ],
    [
      "Peak magnitude",
      points.length ? peak.toFixed(2) + " g" : "—",
      "Session maximum",
    ],
  ];
  return (
    <>
      <div className="toolbar">
        <label>
          Recording{" "}
          <select
            value={id ?? ""}
            onChange={(e) => {
              pick(e.target.value);
              setCursor(null);
            }}
            disabled={!ids.length}
          >
            {!ids.length && <option value="">No session selected</option>}
            {ids.map((k) => (
              <option key={k}>{k}</option>
            ))}
          </select>
        </label>
        <button
          onClick={() => downloadSamples(id, points)}
          disabled={!points.length}
        >
          ↓ &nbsp;Export CSV
        </button>
      </div>
      <div className="metrics">
        {metrics.map(([name, value, detail]) => (
          <div key={name}>
            <small>{name}</small>
            <strong>{value}</strong>
            <span>{detail}</span>
          </div>
        ))}
      </div>
      <div className="layout">
        <div className="stack">
          <section className="panel pad">
            <div className="chart-head">
              <div>
                <small>INERTIAL SIGNAL</small>
                <h2>Acceleration trace</h2>
              </div>
              <div className="segments">
                {[15, 60, 0].map((n) => (
                  <button
                    key={n}
                    aria-pressed={n === windowSize}
                    onClick={() => setWindowSize(n)}
                  >
                    {n ? n + " s" : "All"}
                  </button>
                ))}
              </div>
            </div>
            {points.length ? (
              <React.Suspense
                fallback={<p className="empty">Loading trace…</p>}
              >
                <Trace points={visible} origin={origin} />
              </React.Suspense>
            ) : (
              <p className="empty" role="status">
                {empty}
              </p>
            )}
            {windowSize > 0 && end > minimumEnd && (
              <div className="scrub">
                <label>
                  Window end{" "}
                  <input
                    type="range"
                    min={minimumEnd}
                    max={end}
                    step="any"
                    value={viewEnd}
                    onChange={(e) => setCursor(Number(e.target.value))}
                  />
                </label>
                <button
                  disabled={cursor === null}
                  onClick={() => setCursor(null)}
                >
                  Latest
                </button>
              </div>
            )}
            <div className="legend">
              <span>
                <i />
                Acceleration magnitude
              </span>
              <span>{status}</span>
            </div>
            {index.error && points.length > 0 && (
              <p role="status">{index.error}</p>
            )}
          </section>
          <Distribution points={points} />
        </div>
        <Device live={live} />
      </div>
    </>
  );
}

function App() {
  const [live, setLive] = useState(false);
  const [user, setUser] = useState(undefined);
  useEffect(() => onAuthStateChanged(auth, setUser), []);
  return (
    <>
      <header>
        <div className="shell brand">
          <b className="logo">∿</b>
          <strong>MYOSA</strong>
          <span>Motion laboratory</span>
        </div>
      </header>
      <main className="shell">
        <div className="heading">
          <div>
            <small>WEARABLE MONITORING</small>
            <h1>Motion telemetry</h1>
          </div>
          <label className="source">
            Data source
            <select
              aria-label="Data source"
              value={live ? "live" : "demo"}
              onChange={(e) => setLive(e.target.value === "live")}
            >
              <option value="demo">Demo data</option>
              <option value="live">Firebase</option>
            </select>
          </label>
        </div>
        {live && user && (
          <button onClick={() => signOut(auth)}>Sign out</button>
        )}
        {live && user === undefined ? (
          <p>Checking sign-in…</p>
        ) : live && !user ? (
          <Access />
        ) : (
          <Monitor key={live ? user.uid : "demo"} live={live} />
        )}
      </main>
    </>
  );
}
createRoot(document.getElementById("root")).render(<App />);
