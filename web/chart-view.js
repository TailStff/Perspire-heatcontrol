'use strict';

// DOM rendering for the dashboard. Data fetching and time-window state changes
// belong to chart-controller.js; TimeSeriesCharts remains application-independent.
function renderChartNote(view) {
  if (!view) return;
  const range = chartQueryRange(view);
  const labels = {average: 'Moyenne', min: 'Minimum', max: 'Maximum'};
  $('#chart-note').textContent = 'Fuseau local : ' + HeatLocale.timeZone + ' · ' + labels[range.aggregation] +
    ' par intervalle de ' + range.interval + ' s. Survolez une courbe pour consulter une valeur agrégée.';
}

// A code limits rendering to one quantity view, including all its sensor series.
// Global changes still call renderCharts() to update the entire dashboard.
function renderCharts(onlyCode = null) {
  const container = $('#charts');
  const selected = state.quantities.filter(q => state.selectedCodes.has(q.code));
  if (!selected.length) { container.textContent = 'Sélectionnez une grandeur à afficher.'; return; }
  if (!state.selectedDevices.size) { container.textContent = 'Sélectionnez une sonde à afficher.'; return; }
  const codes = new Set(selected.map(q => q.code));
  for (const child of [...container.children]) {
    if (onlyCode !== null && child.dataset.chartView !== onlyCode) continue;
    if (!codes.has(child.dataset.chartView) || child.chartView !== state.chartViews.get(child.dataset.chartView))
      child.remove();
  }
  let index = 0;
  for (const quantity of selected) {
    const data = state.chartData.get(quantity.code);
    const view = state.chartViews.get(quantity.code);
    if (!data || !view) continue;
    if (onlyCode !== null && quantity.code !== onlyCode) { ++index; continue; }
    let wrapper = [...container.children].find(node => node.dataset.chartView === quantity.code);
    if (!wrapper) {
      wrapper = document.createElement('section');
      wrapper.dataset.chartView = quantity.code;
      wrapper.chartView = view;
      wrapper.className = 'chart-view';
      wrapper.append(HeatChartNavigation.create(view, quantity.label,
        (from, to, full) => action(() => navigateChart(quantity.code, from, to, full))()));
    }
    const navigation = wrapper.firstElementChild;
    navigation.sync();
    navigation.setOverview(view.overviewData, overview => HeatCharts.overview(quantity, overview, state.devices));
    wrapper.classList.toggle('is-loading', !!view.pending);
    if (!state.hiddenChartDevices.has(quantity.code)) state.hiddenChartDevices.set(quantity.code, new Set());
    const card = HeatCharts.draw(quantity, data, state.selectedDevices, $('#chart-mode').value,
      state.devices, state.hiddenChartDevices.get(quantity.code));
    if (wrapper.children.length > 1) wrapper.children[1].replaceWith(card); else wrapper.append(card);
    if (container.children[index] !== wrapper) container.insertBefore(wrapper, container.children[index] || null);
    ++index;
  }
  for (const node of [...container.childNodes]) if (node.nodeType === Node.TEXT_NODE) node.remove();
  if (!index && onlyCode === null) container.textContent = 'Aucune courbe disponible pour cette sélection.';
  renderChartNote(state.chartViews.get(selected[0].code));
}

// Recalculate SVG coordinates when the available width changes.
let lastChartWidth = 0;
function updateChartSize() {
  const width = $('#charts').clientWidth;
  if (width > 0 && width !== lastChartWidth) {
    lastChartWidth = width;
    requestAnimationFrame(() => renderCharts());
  }
}
if (typeof ResizeObserver !== 'undefined') {
  const chartSizeObserver = new ResizeObserver(updateChartSize);
  chartSizeObserver.observe($('#charts'));
} else window.addEventListener('resize', updateChartSize);
