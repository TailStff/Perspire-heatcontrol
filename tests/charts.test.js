'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const charts = require('../web/charts.js');

test('Bezier paths handle empty, single and repeated coordinates', () => {
  assert.equal(charts.bezierPath([]), '');
  assert.equal(charts.bezierPath([[1, 2]]), 'M 1 2');
  const path = charts.bezierPath([[0, 0], [1, 2], [1, 3], [2, 1]]);
  assert.match(path, /^M 0 0 C /);
  assert.doesNotMatch(path, /NaN|Infinity/);
});

test('Value bounds support empty data and fixed limits', () => {
  const [min, max] = charts.displayRange([{points: [[0, 10], [1, 20]]}], {min: 0});
  assert.equal(min, 0);
  assert.ok(max > 20);
  assert.ok(charts.displayRange([])[0] < charts.displayRange([])[1]);
  assert.deepEqual(charts.displayRange([], {min: 0, max: 100}), [0, 100]);
});

test('Gap policy keeps the boundary connected and splits larger gaps', () => {
  const hour = 3600000;
  const points = [[0, 1], [4 * hour, 2], [8 * hour + 1, 3]];
  const segments = charts.splitSegments(points, 60000, 24 * hour, ({rangeMs}) => rangeMs === 24 * hour ? 4 * hour : Infinity);
  assert.equal(segments.length, 2);
  assert.equal(segments[0].length, 2);
  assert.equal(charts.splitSegments(points, 60000, hour, () => Infinity).length, 1);
});

test('Ticks are ordered and bounded for several widths and ranges', () => {
  const start = Date.parse('2026-03-28T12:17:00Z');
  for (const hours of [1, 24, 72, 168]) for (const width of [170, 500, 1400]) {
    const end = start + hours * 3600000;
    const {ticks} = charts.shortTimeTicks(start, end, width);
    assert.ok(ticks.length > 0 && ticks.length <= 24);
    ticks.forEach((time, index) => {
      assert.ok(time >= start && time <= end);
      if (index) assert.ok(time > ticks[index - 1]);
    });
  }
});

// Minimal DOM used to exercise the renderer without a browser dependency.
class TestNode {
  constructor(tag) {
    this.tag = tag; this.children = []; this.attributes = {}; this.dataset = {};
    this.classList = {toggle() {}};
  }
  setAttribute(key, value) { this.attributes[key] = String(value); }
  append(...nodes) { this.children.push(...nodes); }
  addEventListener() {}
  replaceWith(node) { this.replacement = node; }
  focus() {}
  querySelectorAll() {
    return this.children.flatMap(node => node instanceof TestNode
      ? [...(node.className === 'chart-legend-button' ? [node] : []), ...node.querySelectorAll()] : []);
  }
}

test('Legend visibility survives rendering with the same set', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  try {
    const renderer = charts.createRenderer({locale: 'en-GB'});
    const spec = {title: 'Test', from: 0, to: 86400000, intervalMs: 60000, series: [
      {id: 'a', points: [[1000, 10], [2000, 12]]},
      {id: 'b', points: [[1000, 20]]}
    ]};
    const hiddenIds = new Set();
    const card = renderer.render(spec, {hiddenIds});
    card.querySelectorAll()[0].onclick();
    assert.ok(hiddenIds.has('a'));
    const refreshed = renderer.render(spec, {hiddenIds});
    assert.equal(refreshed.querySelectorAll()[0].attributes['aria-pressed'], 'false');
    refreshed.querySelectorAll()[0].onclick();
    assert.equal(hiddenIds.size, 0);
    assert.deepEqual(spec.series[0].points, [[1000, 10], [2000, 12]]);
    assert.throws(() => renderer.render({...spec, to: 0}), RangeError);
  } finally { global.document = previous; }
});

test('Color suggestions avoid colors already in use', () => {
  const first = charts.suggestColor();
  assert.notEqual(charts.suggestColor([first.toUpperCase()]), first);
});
