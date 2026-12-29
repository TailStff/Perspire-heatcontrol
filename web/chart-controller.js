'use strict';

// Heat Control owns time windows, requests and their lifecycle. The view only
// renders the resulting data and reports navigation gestures.
function resetChartVisibility() {
  for (const hidden of state.hiddenChartDevices.values()) hidden.clear();
}

function chartWindow() {
  const period = $('#chart-period').value;
  const to = period === 'custom' ? HeatLocale.parseLocalInput($('#chart-to').value) : Date.now();
  const from = period === 'custom' ? HeatLocale.parseLocalInput($('#chart-from').value) : to - Number(period) * 3600000;
  if (!Number.isFinite(from) || !Number.isFinite(to) || from >= to)
    throw new Error('Choisissez une période locale valide, avec un début avant la fin.');
  return {from, to, domainFrom: from, domainTo: to, live: period !== 'custom',
    followAllowed: period !== 'custom', request: 0, move: 0, interacting: false};
}

function chartQueryRange({from, to}) {
  const selection = $('#chart-interval').value;
  const niceIntervals = [1, 10, 60, 300, 900, 3600, 7200, 86400, 604800, 2592000];
  const minimum = Math.max(1, Math.ceil((to - from) / 400000));
  const interval = selection === 'auto' ? (niceIntervals.find(n => n >= minimum) || minimum) : Number(selection);
  return {from: new Date(from).toISOString(), to: new Date(to).toISOString(),
    interval, aggregation: $('#chart-aggregation').value};
}

function resetChartWindows() {
  // Replacing the views also invalidates requests made for the old period.
  state.chartViews.clear();
  state.chartData.clear();
}

function seriesParameters(code, range, devices) {
  const params = new URLSearchParams({code, from: range.from, to: range.to,
    interval: String(range.interval), aggregation: range.aggregation});
  for (const device of devices) params.append('device', device);
  return params;
}

async function loadChartSeries(code, automatic) {
  if (!state.chartViews.has(code)) state.chartViews.set(code, chartWindow());
  const view = state.chartViews.get(code);
  if (view.interacting || (automatic && view.pending)) return;
  if (view.live) {
    const duration = view.domainTo - view.domainFrom;
    view.domainTo = Date.now(); view.domainFrom = view.domainTo - duration;
    view.from = view.domainFrom; view.to = view.domainTo;
  }
  const request = ++view.request;
  const range = chartQueryRange(view);
  const domain = chartQueryRange({from: view.domainFrom, to: view.domainTo});
  const devices = [...state.selectedDevices];
  const overviewKey = JSON.stringify([domain, [...devices].sort()]);
  const full = range.from === domain.from && range.to === domain.to;
  const reuseOverview = view.overviewKey === overviewKey && Date.now() - view.overviewUpdated < 60000;
  try {
    const [data, overview] = await Promise.all([
      api('series?' + seriesParameters(code, range, devices)),
      full || reuseOverview ? Promise.resolve(null) : api('series?' + seriesParameters(code, domain, devices))
    ]);
    if (state.chartViews.get(code) !== view || request !== view.request || view.interacting) return;
    if (full || overview) {
      view.overviewData = full ? data : overview;
      view.overviewKey = overviewKey;
      view.overviewUpdated = Date.now();
    }
    view.pending = false;
    view.renderedLive = view.live;
    state.chartData.set(code, data);
  } catch (error) {
    if (state.chartViews.get(code) === view && request === view.request) throw error;
  }
}

async function loadCharts(onlyCode = null, automatic = false) {
  const codes = state.quantities.filter(q => state.selectedCodes.has(q.code)).map(q => q.code);
  for (const code of [...state.chartViews.keys()]) if (!codes.includes(code)) {
    state.chartViews.delete(code); state.chartData.delete(code);
  }
  if (!state.selectedDevices.size || !codes.length) {
    for (const view of state.chartViews.values()) ++view.request;
    state.chartData.clear(); renderCharts(); return;
  }
  // A failure in one quantity must not prevent successful views from rendering.
  const results = await Promise.allSettled(codes.filter(code => !onlyCode || code === onlyCode)
    .map(code => loadChartSeries(code, automatic)));
  renderCharts(onlyCode);
  const failure = results.find(result => result.status === 'rejected');
  if (failure) throw failure.reason;
}

async function navigateChart(code, from, to, full) {
  const view = state.chartViews.get(code);
  if (!view) return;
  const displayed = state.chartData.get(code);
  const previous = view.pending && displayed
    ? {from: Date.parse(displayed.from), to: Date.parse(displayed.to), live: view.renderedLive}
    : {from: view.from, to: view.to, live: view.live};
  view.from = from; view.to = to; view.live = full && view.followAllowed;
  const move = ++view.move;
  view.pending = true;
  ++view.request;
  renderCharts(code);
  try { await loadCharts(code); }
  catch (error) {
    if (state.chartViews.get(code) === view && move === view.move) {
      Object.assign(view, previous, {pending: false});
      ++view.request;
      renderCharts(code);
    }
    throw error;
  }
}
