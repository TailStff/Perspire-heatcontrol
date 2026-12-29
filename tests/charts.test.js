'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const charts = require('../web/charts.js');

test('Bezier paths handle empty, single and repeated coordinates', () => {
  assert.equal(charts.bezierPath([]), '');
  assert.equal(charts.bezierPath([]), '');
  assert.equal(charts.bezierPath([[1, 2]]), 'M 1 2');
  const path = charts.bezierPath([[0, 0], [1, 2], [1, 3], [2, 1]]);
  assert.match(path, /^M 0 0 C /);
  assert.doesNotMatch(path, /NaN|Infinity/);
});

test('Bezier interpolation stays within each segment value range', () => {
  for (const points of [
    [[0, 0], [1, 10], [2, 0], [3, 5]],
    [[0, 2], [1, 2], [4, 2]],
    [[0, 0], [0.01, 5], [8, 6], [8.1, 20]],
    [[0, 1], [1, 0], [1, 5], [2, 3]]
  ]) {
    const tokens = charts.bezierPath(points).split(' ');
    assert.equal(tokens.shift(), 'M');
    tokens.splice(0, 2);
    let previousY = points[0][1], segment = 0;
    while (tokens.length) {
      const command = tokens.shift();
      assert.ok(command === 'C' || command === 'L');
      const values = tokens.splice(0, command === 'C' ? 6 : 2).map(Number);
      assert.ok(values.every(Number.isFinite));
      const endY = values[values.length - 1];
      if (command === 'C') for (let step = 0; step <= 100; step++) {
        const t = step / 100, u = 1 - t;
        const value = u ** 3 * previousY + 3 * u ** 2 * t * values[1] +
          3 * u * t ** 2 * values[3] + t ** 3 * endY;
        assert.ok(value >= Math.min(previousY, endY) - 1e-9 && value <= Math.max(previousY, endY) + 1e-9);
      }
      assert.deepEqual(values.slice(-2), points[++segment]);
      previousY = endY;
    }
    assert.equal(segment, points.length - 1);
  }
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

test('Continuity uses observation times when bucket timestamps differ', () => {
  const hour = 3600000, minute = 60000;
  const points = [
    [0, 10, 1, 50 * minute, 50 * minute],
    [4.5 * hour, 20, 1, 4.5 * hour, 4.5 * hour]
  ];
  assert.equal(charts.splitSegments(points, 1.5 * hour, 24 * hour, () => 4 * hour).length, 1);
  points[1][3] = 4 * hour + 50 * minute + 1;
  assert.equal(charts.splitSegments(points, 1.5 * hour, 24 * hour, () => 4 * hour).length, 2);
});

test('Leading samples connect at the boundary without bridging long gaps', () => {
  const previous = [900, 10], points = [[1000, 20], [2000, 22]];
  const leading = charts.prepareLeading(points, previous, 1100, 1000, 1000, 10000);
  assert.deepEqual(leading.points, [[1100, 20], [2000, 22]]);
  assert.deepEqual(leading.boundary, [1000, 15]);
  assert.deepEqual(points, [[1000, 20], [2000, 22]]);
  assert.deepEqual(charts.prepareLeading(points, previous, 1100, 1000, 1000, 10000, undefined, 'step').boundary, [1000, 10]);
  assert.equal(charts.prepareLeading(points, previous, 1100, 1000, 1000, 10000, undefined, 'points').boundary, null);
  assert.equal(charts.leadingBoundary([0, 10], [[10000, 20]], 9000, 1000, 10000), null);
  assert.equal(charts.leadingBoundary(null, points, 1000, 1000, 10000), null);
  assert.equal(charts.leadingBoundary(previous, points, 1000, 1000, 10000), null);
});

test('Trailing samples interpolate or hold within the continuity limit', () => {
  const points = [[0, 10], [1000, 20]];
  assert.deepEqual(charts.prepareTrailing(points, [3000, 40], 1500, 2000, 1000, 2000),
    [[0, 10], [1000, 20], [1500, 20], [2000, 20 + 20 * 500 / 1500]]);
  assert.deepEqual(charts.prepareTrailing(points, [3000, 40], 1500, 2000, 1000, 2000, undefined, 'step'),
    [[0, 10], [1000, 20], [1500, 20], [2000, 20]]);
  assert.deepEqual(charts.prepareTrailing(points, [10000, 40], 1500, 2000, 1000, 2000),
    [[0, 10], [1000, 20], [1500, 20]]);
  assert.deepEqual(charts.prepareTrailing(points, null, 1500, 10000, 1000, 10000, undefined, 'line', true),
    [[0, 10], [1000, 20], [1500, 20], [4500, 20]]);
  assert.deepEqual(charts.prepareTrailing(points, null, 1500, 2000, 1000, 2000, undefined, 'points', true), points);
  assert.deepEqual(points, [[0, 10], [1000, 20]]);
});

test('A window between observations is clipped without inventing samples', () => {
  const previous = [0, 10], next = [10000, 30], limit = () => 10000;
  assert.deepEqual(charts.emptyWindowBridge(previous, next, 4000, 6000, 1000, limit), [[4000, 18], [6000, 22]]);
  assert.deepEqual(charts.emptyWindowBridge(previous, next, 4000, 6000, 1000, limit, 'step'), [[4000, 10], [6000, 10]]);
  assert.equal(charts.emptyWindowBridge(previous, next, 4000, 6000, 1000, () => 9999), null);
  assert.equal(charts.emptyWindowBridge(previous, null, 4000, 6000, 1000, limit), null);
  assert.equal(charts.emptyWindowBridge(null, next, 4000, 6000, 1000, limit), null);
  assert.equal(charts.emptyWindowBridge(previous, next, 4000, 6000, 1000, limit, 'points'), null);
  assert.deepEqual(charts.nearestPoint([{points: []}], 0, 0,
    {start: 4000, end: 6000, left: 0, plotWidth: 100, x: x => x, y: y => y}), undefined);
});

test('Indexed nearest-point search matches a full scan', () => {
  const geometry = {start: 0, end: 10000, left: 50, plotWidth: 700, min: 0, max: 100,
    x: t => 50 + t * .07, y: v => 250 - v * 2};
  const series = Array.from({length: 4}, (_, s) => ({
    id: String(s), points: Array.from({length: 300}, (_, i) =>
      [i * 32 + s * 3, (i * 37 + s * 19) % 120, i])
  }));
  for (let i = 0; i < 80; i++) {
    const px = 30 + (i * 173) % 750, py = (i * 67) % 300;
    let expected, best = Infinity;
    for (const item of series) for (const [time, value, count] of item.points) {
      if (value < geometry.min || value > geometry.max) continue;
      const distance = (geometry.x(time) - px) ** 2 + (geometry.y(value) - py) ** 2;
      if (distance < best) { best = distance; expected = {series: item, time, value, count}; }
    }
    assert.deepEqual(charts.nearestPoint(series, px, py, geometry), expected);
  }
  assert.equal(charts.nearestPoint([], 0, 0, geometry), undefined);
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
    this.listeners = {}; this.parent = null;
    this.classList = {toggle() {}};
  }
  setAttribute(key, value) { this.attributes[key] = String(value); }
  detach(node) {
    if (node.parent) node.parent.children.splice(node.parent.children.indexOf(node), 1);
    node.parent = this;
  }
  append(...nodes) { for (const node of nodes) { this.detach(node); this.children.push(node); } }
  insertBefore(node, reference) {
    this.detach(node);
    this.children.splice(this.children.indexOf(reference), 0, node);
  }
  addEventListener(type, handler) { (this.listeners[type] ||= []).push(handler); }
  emit(type, event = {}) { for (const handler of this.listeners[type] || []) handler(event); }
  matches() { return false; }
  replaceWith(node) { this.replacement = node; }
  focus() {}
  querySelectorAll() {
    return this.children.flatMap(node => node instanceof TestNode
      ? [...(node.className === 'chart-legend-button' ? [node] : []), ...node.querySelectorAll()] : []);
  }
}

test('Continuity can be overridden per series and applies to window boundaries', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  try {
    const renderer = charts.createRenderer({gapPolicy: () => 1000});
    const points = [[2000, 10], [8000, 20]];
    const spec = {title: 'Test', from: 1000, to: 9000, intervalMs: 100,
      continuity: 'always', series: [
        {id: 'battery', points, previous: [0, 5], next: [10000, 25]},
        {id: 'temperature', points, continuity: 'auto'}
      ]};
    const find = (node, tag) => node.tag === tag ? node :
      (node.children || []).map(child => find(child, tag)).find(Boolean);
    const groups = find(renderer.render(spec), 'g').children.filter(node => node.tag === 'g');
    assert.ok(groups[0].children.some(node => node.tag === 'path'));
    assert.equal(groups[1].children.filter(node => node.tag === 'circle').length, 2);
    const empty = {...spec, series: [{id: 'battery', points: [], previous: [0, 5], next: [10000, 25]}]};
    assert.ok(find(renderer.render(empty), 'g').children[0].children.some(node => node.tag === 'path'));
    assert.equal(find(renderer.render(empty, {mode: 'points'}), 'svg'), undefined);
  } finally { global.document = previous; }
});

test('Continuity analysis is reused for boundaries, segments and legend toggles', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  try {
    let calls = 0;
    const renderer = charts.createRenderer({gapPolicy: () => { calls++; return 20000; }});
    const card = renderer.render({title: 'Test', from: 1000, to: 10000, intervalMs: 1000,
      series: [{id: 'a', points: [[2000, 20], [3000, 25]], previous: [0, 10], next: [11000, 30]}]});
    assert.equal(calls, 1);
    card.querySelectorAll()[0].onclick();
    assert.equal(calls, 1);
  } finally { global.document = previous; }
});

test('Pointer updates are coalesced and cancelled when leaving the chart', () => {
  const old = {document: global.document, request: global.requestAnimationFrame, cancel: global.cancelAnimationFrame};
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const frames = new Map(); let sequence = 0, readouts = 0;
  global.requestAnimationFrame = fn => { frames.set(++sequence, fn); return sequence; };
  global.cancelAnimationFrame = id => frames.delete(id);
  try {
    const renderer = charts.createRenderer({labels: {readout: () => { readouts++; return 'value'; }}});
    const card = renderer.render({title: 'Test', from: 0, to: 1000, series: [{id: 'a', points: [[0, 1], [1000, 2]]}]});
    const find = (node, tag) => node.tag === tag ? node :
      (node.children || []).map(child => find(child, tag)).find(Boolean);
    const svg = find(card, 'svg');
    svg.getBoundingClientRect = () => ({left: 0, top: 0, width: 880, height: 300});
    svg.emit('pointermove', {clientX: 100, clientY: 100});
    svg.emit('pointermove', {clientX: 200, clientY: 100});
    assert.equal(frames.size, 1);
    const [id, update] = [...frames][0]; frames.delete(id); update();
    assert.equal(readouts, 1);
    svg.emit('pointermove', {clientX: 200, clientY: 100});
    const [nextId, nextUpdate] = [...frames][0]; frames.delete(nextId); nextUpdate();
    assert.equal(readouts, 1);
    svg.emit('pointermove', {clientX: 300, clientY: 100});
    svg.emit('pointerleave');
    assert.equal(frames.size, 0);
  } finally {
    global.document = old.document; global.requestAnimationFrame = old.request; global.cancelAnimationFrame = old.cancel;
  }
});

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

test('All drawing modes render the expected series', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  try {
    const renderer = charts.createRenderer({locale: 'en-GB'});
    const spec = {title: 'Test', from: 0, to: 86400000, intervalMs: 60000,
      series: [{id: 'a', points: [[0, 1], [60000, 2], [120000, 3]]}]};
    for (const mode of ['line', 'bezier', 'step', 'points']) {
      const plot = find(renderer.render(spec, {mode}), 'g');
      assert.ok(plot);
      const group = plot.children.find(node => node.tag === 'g');
      assert.equal(group.children.filter(node => node.tag === 'path').length, mode === 'points' ? 0 : 1);
      assert.equal(group.children.filter(node => node.tag === 'circle').length, mode === 'points' ? 3 : 0);
      assert.equal(plot.children.filter(node => node.tag === 'circle').length, 1);
    }
  } finally { global.document = previous; }
});

test('Render a bridged window with an empty measurement list', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  try {
    const spec = {title: 'Test', from: 4000, to: 6000, intervalMs: 1000,
      series: [{id: 'a', points: [], previous: [0, 10], next: [10000, 30]}]};
    const renderer = charts.createRenderer({gapPolicy: () => 10000});
    for (const mode of ['line', 'bezier', 'step']) {
      const card = renderer.render(spec, {mode});
      const group = find(card, 'g').children.find(node => node.tag === 'g');
      assert.equal(group.children.filter(node => node.tag === 'path').length, 1);
      assert.equal(card.querySelectorAll().length, 1);
    }
    assert.equal(find(renderer.render(spec, {mode: 'points'}), 'svg'), undefined);
    assert.equal(find(charts.createRenderer({gapPolicy: () => 9999}).render(spec), 'svg'), undefined);
  } finally { global.document = previous; }
});

test('Large point plots batch SVG nodes', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  try {
    const points = Array.from({length: 2500}, (_, i) => [i, i % 10]);
    const card = charts.createRenderer().render({title: 'Test', from: 0, to: 2500,
      series: [{id: 'a', points}]}, {mode: 'points'});
    const group = find(card, 'g').children.find(node => node.tag === 'g');
    assert.equal(group.children.length, 2);
    assert.ok(group.children.every(node => node.tag === 'path'));
  } finally { global.document = previous; }
});

test('Legend highlighting raises the hovered series and restores the original order', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  const spec = {title: 'Test', from: 0, to: 3600000, intervalMs: 60000, series: [
    {id: 'a', points: [[0, 1], [60000, 2]]},
    {id: 'b', points: [[0, 2], [60000, 3]]}
  ]};
  try {
    for (const behavior of ['none', 'foreground', 'foreground-dim']) {
      const renderer = charts.createRenderer({legendHighlight: behavior});
      const card = renderer.render(spec);
      const plot = find(card, 'g'), [first, second, marker] = plot.children;
      const button = card.querySelectorAll()[0];
      button.emit('pointerenter', {pointerType: 'mouse'});
      if (behavior === 'none') {
        assert.deepEqual(plot.children, [first, second, marker]);
        continue;
      }
      assert.deepEqual(plot.children, [second, first, marker]);
      assert.equal(second.attributes.opacity, behavior === 'foreground-dim' ? '0.5' : '1');
      assert.equal(first.attributes.opacity, '1');
      button.emit('pointerleave');
      assert.deepEqual(plot.children, [first, second, marker]);
      assert.equal(second.attributes.opacity, '1');
      button.emit('pointerenter', {pointerType: 'touch'});
      assert.deepEqual(plot.children, [first, second, marker]);
    }
    const renderer = charts.createRenderer({legendHighlight: 'foreground-dim'});
    const card = renderer.render(spec, {legendHighlight: 'none'});
    card.querySelectorAll()[0].emit('pointerenter', {pointerType: 'mouse'});
    assert.equal(find(card, 'g').children.length, 3);
  } finally { global.document = previous; }
});

test('Switching legend highlights preserves the order of the other series', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  try {
    const spec = {title: 'Test', from: 0, to: 1000, series:
      ['a', 'b', 'c'].map((id, i) => ({id, points: [[0, i], [1000, i + 1]]}))};
    const card = charts.createRenderer({legendHighlight: 'foreground-dim'}).render(spec);
    const plot = find(card, 'g'), original = plot.children.slice(), buttons = card.querySelectorAll();
    for (const index of [1, 0, 2, 1]) {
      buttons[index].emit('pointerenter', {pointerType: 'mouse'});
      assert.equal(plot.children.at(-2), original[index]);
      if (index !== 1) buttons[index].emit('pointerleave');
    }
    buttons[1].emit('pointerleave');
    assert.deepEqual(plot.children, original);
  } finally { global.document = previous; }
});

test('Legend dim opacity supports renderer defaults and per-view overrides', () => {
  const previous = global.document;
  global.document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text})
  };
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  const spec = {title: 'Test', from: 0, to: 3600000, series: [
    {id: 'a', points: [[0, 1]]}, {id: 'b', points: [[0, 2]]}
  ]};
  try {
    const renderer = charts.createRenderer({legendHighlight: 'foreground-dim', legendDimOpacity: 0.25});
    for (const [view, expected] of [[{}, '0.25'], [{legendDimOpacity: 0}, '0'],
      [{legendDimOpacity: 0.8}, '0.8'], [{legendDimOpacity: 2}, '1'], [{legendDimOpacity: NaN}, '0.25']]) {
      const card = renderer.render(spec, view);
      const plot = find(card, 'g'), second = plot.children[1];
      card.querySelectorAll()[0].emit('pointerenter', {pointerType: 'mouse'});
      assert.equal(second.attributes.opacity, expected);
      card.querySelectorAll()[0].emit('pointerleave');
      assert.equal(second.attributes.opacity, '1');
    }
    const defaultRenderer = charts.createRenderer({legendHighlight: 'foreground-dim'});
    const card = defaultRenderer.render(spec), second = find(card, 'g').children[1];
    card.querySelectorAll()[0].emit('pointerenter', {pointerType: 'mouse'});
    assert.equal(second.attributes.opacity, '0.5');
  } finally { global.document = previous; }
});

test('Color suggestions avoid colors already in use', () => {
  const first = charts.suggestColor();
  assert.notEqual(charts.suggestColor([first.toUpperCase()]), first);
});

test('Heat Control adapter renders its API data and preserves the 24-hour gap rule', () => {
  const fs = require('node:fs'), path = require('node:path'), vm = require('node:vm');
  const source = ['locale.js', 'charts.js', 'chart-adapter.js']
    .map(file => fs.readFileSync(path.join(__dirname, '../web', file), 'utf8')).join('\n');
  const document = {
    createElement: tag => new TestNode(tag),
    createElementNS: (_, tag) => new TestNode(tag),
    createTextNode: text => ({text}),
    getElementById: () => ({clientWidth: 900})
  };
  const adapter = vm.runInNewContext(source + '\nHeatCharts', {document});
  const start = Date.parse('2026-01-01T00:00:00Z'), hour = 3600000;
  const data = {from: new Date(start).toISOString(), to: new Date(start + 24 * hour).toISOString(), interval: 60,
    series: [{sensorId: 'l:a', name: 'Room', points: [0, 4 * hour, 8 * hour + 1].map(offset =>
      ({timestamp: new Date(start + offset).toISOString(), value: 20, count: 1}))},
      {sensorId: 'z:b', name: 'Office', points: [{timestamp: new Date(start).toISOString(), value: 22, count: 1}]}]};
  const find = (node, tag) => node.tag === tag ? node :
    (node.children || []).map(child => find(child, tag)).find(Boolean);
  const card = adapter.draw({label: 'Temperature', unit: '°C', icon: 'temperature'}, data, new Set(['l:a', 'z:b']), 'line');
  const plot = find(card, 'g');
  const group = plot.children.find(node => node.tag === 'g');
  assert.equal(group.children.filter(node => node.tag === 'path').length, 1);
  assert.equal(group.children.filter(node => node.tag === 'circle').length, 1);
  const other = plot.children[1];
  card.querySelectorAll()[0].emit('pointerenter', {pointerType: 'mouse'});
  assert.equal(other.attributes.opacity, '0.25');
  card.querySelectorAll()[0].emit('pointerleave');
  assert.equal(other.attributes.opacity, '1');
  // Dense bursts elsewhere must not turn a 3 h 40 gap into a break.
  for (const hours of [6, 12, 24, 168]) {
    const sparse = {...data, to: new Date(start + hours * hour).toISOString(),
      series: [{sensorId: 'l:a', points: [0, 60000, 120000, 120000 + 220 * 60000].map(offset =>
        ({timestamp: new Date(start + offset).toISOString(), value: 20, count: 1}))}]};
    for (const mode of ['line', 'bezier', 'step']) {
      const rendered = adapter.draw({label: 'Temperature'}, sparse, new Set(['l:a']), mode);
      const series = find(rendered, 'g').children.find(node => node.tag === 'g');
      assert.equal(series.children.filter(node => node.tag === 'path').length, 1, hours + 'h / ' + mode);
      assert.equal(series.children.filter(node => node.tag === 'circle').length, 0);
    }
  }
  const interrupted = {...data, to: new Date(start + 12 * hour).toISOString(),
    series: [{sensorId: 'l:a', points: [0, 5 * hour].map(offset =>
      ({timestamp: new Date(start + offset).toISOString(), value: 20, count: 1}))}]};
  const groupAfterGap = find(adapter.draw({label: 'Temperature'}, interrupted, new Set(['l:a']), 'line'), 'g')
    .children.find(node => node.tag === 'g');
  assert.equal(groupAfterGap.children.filter(node => node.tag === 'circle').length, 2);
  const battery = {code: 'BAT', label: 'Tension batterie', icon: 'other'};
  assert.equal(adapter.defaultContinuity(battery), 'always');
  assert.equal(adapter.defaultContinuity({code: 'TMP', icon: 'battery'}), 'auto');
  const batteryGroup = find(adapter.draw(battery, interrupted, new Set(['l:a']), 'line'), 'g')
    .children.find(node => node.tag === 'g');
  assert.ok(batteryGroup.children.some(node => node.tag === 'path'));
  const automatic = find(adapter.draw({label: 'Temperature', icon: 'temperature'}, interrupted, new Set(['l:a']), 'line'), 'g')
    .children.find(node => node.tag === 'g');
  assert.equal(automatic.children.filter(node => node.tag === 'circle').length, 2);
  assert.ok(adapter.overview(battery, interrupted, []).children.some(node => node.tag === 'path'));
  // A live window and a zoom both stop at the last actual observation.
  const last = start + 10 * hour, end = start + 11 * hour + 29 * 60000;
  for (const from of [end - 24 * hour, start + 8 * hour]) {
    const liveData = {from: new Date(from).toISOString(), to: new Date(end).toISOString(), interval: 600,
      series: [{sensorId: 'l:a', points: [
        {timestamp: new Date(start + 9 * hour).toISOString(), value: 19, count: 1},
        {timestamp: new Date(last - 5 * 60000).toISOString(), value: 20, count: 1,
          first_sample: new Date(last).toISOString(), last_sample: new Date(last).toISOString()}
      ]}]};
    const group = find(adapter.draw({label: 'Temperature'}, liveData, new Set(['l:a']), 'line'), 'g')
      .children.find(node => node.tag === 'g');
    const path = group.children.find(node => node.tag === 'path').attributes.d;
    const finalX = Number(path.split(' L ').at(-1).split(' ')[0]);
    const expectedX = 75 + (last - from) / (end - from) * (870 - 75 - 22);
    assert.ok(Math.abs(finalX - expectedX) < 1e-8);
  }
  const between = {from: new Date(start + hour).toISOString(), to: new Date(start + 2 * hour).toISOString(),
    interval: 60, series: [{sensorId: 'l:a', points: [],
      previous: {timestamp: new Date(start).toISOString(), value: 10},
      next: {timestamp: new Date(start + 220 * 60000).toISOString(), value: 20}}]};
  const bridged = adapter.draw({label: 'Temperature'}, between, new Set(['l:a']), 'line');
  assert.ok(find(bridged, 'g').children.find(node => node.tag === 'g').children.some(node => node.tag === 'path'));
  const overview = adapter.overview({label: 'Temperature'}, between, []);
  assert.ok(overview.children.some(node => node.tag === 'path'));
  // The compact preview must use the same segments as the full line chart.
  for (const [quantity, source] of [
    [{label: 'Temperature'}, interrupted], [battery, interrupted], [{label: 'Temperature'}, between]
  ]) {
    const full = find(adapter.draw(quantity, source, new Set(['l:a']), 'line'), 'g')
      .children.find(node => node.tag === 'g');
    const preview = adapter.overview(quantity, source, []);
    assert.deepEqual(preview.children.map(node => node.tag), full.children.map(node => node.tag));
  }
});
