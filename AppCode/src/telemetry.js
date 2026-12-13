export function parseSamples(sensorData = {}) {
  const samples = new Map();
  function add(time, value) {
    if (/^\d+$/.test(time) && Number.isFinite(value))
      samples.set(Number(time), value);
  }
  for (const [key, batch] of Object.entries(sensorData ?? {})) {
    if (batch && typeof batch === "object") {
      for (const [time, value] of Object.entries(batch)) add(time, value);
    } else add(key, batch);
  }
  return Array.from(samples, ([x, y]) => ({ x, y })).sort((a, b) => a.x - b.x);
}

export const demo = Object.fromEntries(
  [3, 2, 1].map((id) => {
    const sensorData = {};
    for (let i = 0; i < 1800; i++) {
      const t = i / 20;
      const envelope = 0.12 + 0.85 * Math.sin(t / 8 + id) ** 4;
      const stride = (t * (1.16 + id / 12)) % 1;
      const pulse =
        Math.exp(-((stride - 0.31) ** 2) / 0.004) -
        0.44 * Math.exp(-((stride - 0.57) ** 2) / 0.013);
      sensorData[i * 50] = +(
        1 +
        envelope * pulse +
        0.025 * Math.sin(i * 2.2)
      ).toFixed(4);
    }
    return ["Demo_" + id, { sensorData, stepCount: 100 + 11 * id }];
  }),
);

export function duration(ms) {
  const seconds = Math.floor(ms / 1000);
  return [Math.floor(seconds / 60), seconds % 60]
    .map((n) => String(n).padStart(2, "0"))
    .join(":");
}

export function downloadSamples(session, points) {
  const csv = [
    "timestamp_ms,acceleration_g",
    ...points.map(({ x, y }) => x + "," + y),
  ].join("\n");
  const url = URL.createObjectURL(new Blob([csv], { type: "text/csv" }));
  const link = document.createElement("a");
  link.href = url;
  link.download = session + ".csv";
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
