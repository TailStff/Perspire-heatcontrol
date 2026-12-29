'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const charts = require('../web/charts.js');

test('preparation shares clipped segments without changing samples', () => {
  const spec = {from: 100, to: 500, intervalMs: 20, series: [{
    id: 'a', points: [[100, 20, 1, 115, 115], [130, 30], [400, 40]],
    previous: [90, 10], firstSampleTime: 115, next: [510, 50], lastSampleTime: 400
  }]};
  const original = structuredClone(spec);
  const policy = () => 50;
  const item = charts.prepareSeries(spec, {gapPolicy: policy}).series[0];
  assert.deepEqual(item.segments.map(segment => segment.length), [3, 1]);
  assert.equal(item.segments[0][0][0], 100);
  assert.equal(item.segments[0][1][0], 115);
  assert.deepEqual(spec, original);
  assert.equal(item.points.length, 3);
  assert.ok(item.extent[0][1] <= 20);
});

test('empty windows and continuity overrides follow the same preparation path', () => {
  const spec = {from: 100, to: 200, intervalMs: 10, series: [{
    id: 'battery', points: [], previous: [0, 10], next: [300, 20], continuity: 'always'
  }]};
  const prepared = charts.prepareSeries(spec, {gapPolicy: () => 1});
  assert.equal(prepared.series.length, 1);
  assert.deepEqual(prepared.series[0].segments[0], [[100, 10 + 10 / 3], [200, 10 + 20 / 3]]);
  assert.equal(charts.prepareSeries(spec, {mode: 'points'}).series.length, 0);
  assert.equal(charts.prepareSeries({...spec, series: [{...spec.series[0], continuity: 'auto'}]},
    {gapPolicy: () => 1}).series.length, 0);
});
