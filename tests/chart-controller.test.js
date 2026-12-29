'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../web/chart-controller.js'), 'utf8');

function controller(api) {
  const state = {
    quantities: [{code: 'TMP'}, {code: 'HR'}],
    selectedCodes: new Set(['TMP', 'HR']), selectedDevices: new Set(['l:00124b0000000001']),
    chartViews: new Map(), chartData: new Map(), hiddenChartDevices: new Map()
  };
  const renders = [];
  const controls = {'#chart-period': '24', '#chart-interval': 'auto', '#chart-aggregation': 'average'};
  const context = vm.createContext({state, api, Date, URLSearchParams,
    $: selector => ({value: controls[selector]}), renderCharts: code => { renders.push(code); }});
  vm.runInContext(source, context);
  return {context, state, renders: () => renders.length, renderScopes: renders};
}

test('one failed series does not discard successful views', async () => {
  const {context, state, renders} = controller(async url => {
    if (url.includes('code=HR')) throw new Error('Unavailable');
    return {from: 'start', to: 'end', series: []};
  });
  await assert.rejects(context.loadCharts(), /Unavailable/);
  assert.ok(state.chartData.has('TMP'));
  assert.ok(!state.chartData.has('HR'));
  assert.equal(renders(), 1);
});

test('a late response cannot replace newer data', async () => {
  const pending = [];
  const {context, state} = controller(() => new Promise(resolve => pending.push(resolve)));
  state.selectedCodes = new Set(['TMP']);
  const first = context.loadCharts();
  const second = context.loadCharts();
  pending[1]({series: ['new']});
  await second;
  pending[0]({series: ['old']});
  await first;
  assert.deepEqual(state.chartData.get('TMP').series, ['new']);
});

test('failed navigation restores the displayed window', async () => {
  let fail = false;
  const {context, state} = controller(async () => {
    if (fail) throw new Error('Unavailable');
    return {from: '2026-01-01T00:00:00.000Z', to: '2026-01-02T00:00:00.000Z', series: []};
  });
  state.selectedCodes = new Set(['TMP']);
  await context.loadCharts();
  const view = state.chartViews.get('TMP');
  const previous = {from: view.from, to: view.to, live: view.live};
  fail = true;
  await assert.rejects(context.navigateChart('TMP', view.from + 1000, view.to - 1000, false), /Unavailable/);
  assert.deepEqual({from: view.from, to: view.to, live: view.live}, previous);
  assert.equal(view.pending, false);
});

test('navigation renders only its quantity before and after loading', async () => {
  const {context, state, renderScopes} = controller(async () => ({series: []}));
  await context.loadCharts();
  renderScopes.length = 0;
  const view = state.chartViews.get('TMP');
  await context.navigateChart('TMP', view.from + 1000, view.to - 1000, false);
  assert.deepEqual(renderScopes, ['TMP', 'TMP']);
});
