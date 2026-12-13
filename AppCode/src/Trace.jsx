import React, { useEffect, useRef } from "react";
import Chart from "chart.js/auto";

export default function Trace({ points, origin }) {
  const canvas = useRef(null);
  const chart = useRef(null);
  useEffect(() => {
    chart.current = new Chart(canvas.current, {
      type: "line",
      data: {
        datasets: [
          {
            label: "Acceleration (g)",
            data: [],
            borderColor: "#12a595",
            backgroundColor: "rgba(23,167,146,.09)",
            fill: "origin",
            pointRadius: 0,
            pointHoverRadius: 4,
            borderWidth: 1.7,
          },
        ],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: false,
        parsing: false,
        normalized: true,
        interaction: { intersect: false, mode: "nearest", axis: "x" },
        plugins: {
          legend: { display: false },
          decimation: { enabled: true, algorithm: "min-max" },
          tooltip: {
            callbacks: {
              title: (items) => items[0].parsed.x.toFixed(2) + " s",
            },
          },
        },
        scales: {
          x: {
            type: "linear",
            title: { display: true, text: "Session time (s)" },
            ticks: { maxTicksLimit: 9 },
          },
          y: {
            title: { display: true, text: "Magnitude (g)" },
            grace: "8%",
            ticks: { maxTicksLimit: 6 },
          },
        },
      },
    });
    return () => chart.current.destroy();
  }, []);
  useEffect(() => {
    const instance = chart.current;
    instance.data.datasets[0].data = points.map((p) => ({
      x: (p.x - origin) / 1000,
      y: p.y,
    }));
    instance.update("none");
  }, [points, origin]);
  return (
    <div className="plot">
      <canvas
        ref={canvas}
        role="img"
        aria-label="Acceleration magnitude in g against elapsed session time in seconds"
      />
    </div>
  );
}
