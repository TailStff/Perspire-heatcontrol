'use strict';

/**
 * Adapt Heat Control quantities and devices to the reusable chart renderer.
 * The application owns the selected devices, refresh cycle and chart width.
 */
const HeatCharts = (() => {
  const icons = new Set(['temperature', 'pressure', 'air-quality', 'humidity', 'battery', 'other']);
  const number = new Intl.NumberFormat('fr-FR', {maximumFractionDigits: 3});
  const continuityFloor = 4 * 3600000;
  const gapPolicy = ({intervalMs, rangeMs, usualGapMs, pointCount}) =>
    rangeMs === 24 * 3600000 ? continuityFloor :
      Math.max(continuityFloor, 3 * Math.max(intervalMs || 0, pointCount >= 4 ? usualGapMs || 0 : 0));
  // BAT measurements may be days apart. The display icon does not affect continuity.
  const defaultContinuity = quantity => quantity.code === 'BAT' ? 'always' : 'auto';
  const chartPoint = point => [Date.parse(point.timestamp), point.value, point.count,
    point.first_sample ? Date.parse(point.first_sample) : undefined,
    point.last_sample ? Date.parse(point.last_sample) : undefined];
  const renderer = TimeSeriesCharts.createRenderer({
    locale: 'fr-FR',
    legendHighlight: 'foreground-dim',
    legendDimOpacity: 0.25,
    formatters: {
      time: HeatLocale.axisTime, date: HeatLocale.axisDate, axis: HeatLocale.axis,
      full: HeatLocale.full, number: value => number.format(value)
    },
    labels: {
      empty: 'Aucune mesure pour cette sélection.',
      hint: 'Survolez le graphique pour lire une valeur.',
      allHidden: 'Toutes les courbes sont masquées.',
      show: 'Afficher la courbe', hide: 'Masquer la courbe',
      readout: ({series, time, value, count, unit}) =>
        [series.label, HeatLocale.full(time), number.format(value) + (unit ? ' ' + unit : ''),
          count == null ? '' : count + ' mesure(s)'].filter(Boolean).join(' · ')
    },
    gapPolicy
  });

  /** Convert API data once for both the main chart and its overview. */
  function chartSpec(quantity, data, devices = [], selectedDevices = null) {
    const deviceById = new Map(devices.map(device => [device.sensorId, device]));
    return {
      title: quantity.label, unit: quantity.unit,
      bounds: {min: quantity.display_min, max: quantity.display_max},
      from: Date.parse(data.from), to: Date.parse(data.to), intervalMs: data.interval * 1000,
      continuity: defaultContinuity(quantity),
      series: data.series.filter(series => !selectedDevices || selectedDevices.has(series.sensorId)).map(series => ({
        id: series.sensorId, label: series.name || series.sensorId, color: deviceById.get(series.sensorId)?.color,
        points: series.points.map(chartPoint),
        previous: series.previous ? [Date.parse(series.previous.timestamp), series.previous.value, series.previous.count] : undefined,
        firstSampleTime: Date.parse(series.points[0]?.first_sample),
        next: series.next ? [Date.parse(series.next.timestamp), series.next.value, series.next.count] : undefined,
        lastSampleTime: Date.parse(series.points[series.points.length - 1]?.last_sample)
      }))
    };
  }

  function draw(quantity, data, selectedDevices, mode, devices = [], hiddenDevices = new Set()) {
    const spec = chartSpec(quantity, data, devices, selectedDevices);
    const availableWidth = document.getElementById('charts')?.clientWidth || 880;
    return renderer.render(spec, {
      width: availableWidth - 30, mode, hiddenIds: hiddenDevices,
      createIcon: () => {
        const icon = document.createElement('img');
        icon.className = 'quantity-icon';
        icon.src = '/icons/' + (icons.has(quantity.icon) ? quantity.icon : 'other') + '.svg';
        icon.alt = '';
        return icon;
      }
    });
  }

  /** Suggest a color for a new device using the shared palette. */
  function suggestColor(devices) {
    return TimeSeriesCharts.suggestColor(devices.map(device => device.color));
  }
  /** Draw the full reference period behind the window selector. */
  function overview(quantity, data, devices) {
    const ns = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS(ns, 'svg');
    svg.setAttribute('viewBox', '0 0 1000 60');
    svg.setAttribute('preserveAspectRatio', 'none');
    svg.setAttribute('aria-hidden', 'true');
    if (!data) return svg;
    const spec = chartSpec(quantity, data, devices);
    const {from, to} = spec;
    if (!(to > from)) return svg;
    // The preview uses the same clipping, gaps and bounds as the full chart.
    const {series} = TimeSeriesCharts.prepareSeries(spec, {mode: 'line', gapPolicy});
    const [min, max] = TimeSeriesCharts.displayRange(series.map(s => ({points: s.extent})), spec.bounds);
    const x = t => (t - from) / (to - from) * 1000;
    const y = v => 56 - (v - min) / (max - min) * 52;
    for (const s of series) {
      const color = s.color;
      for (const segment of s.segments) {
        const path = document.createElementNS(ns, segment.length === 1 ? 'circle' : 'path');
        if (segment.length === 1) {
          path.setAttribute('cx', x(segment[0][0])); path.setAttribute('cy', y(segment[0][1]));
          path.setAttribute('r', '2'); path.setAttribute('fill', color);
        } else {
          path.setAttribute('d', segment.map(([t, v], i) => (i ? 'L' : 'M') + x(t) + ' ' + y(v)).join(' '));
          path.setAttribute('fill', 'none'); path.setAttribute('stroke', color);
          path.setAttribute('stroke-width', '1.5'); path.setAttribute('vector-effect', 'non-scaling-stroke');
        }
        svg.append(path);
      }
    }
    return svg;
  }
  return {draw, suggestColor, overview, defaultContinuity};
})();
