'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const navigation = require('../web/chart-navigation.js');

test('handles map to the reference period', () => {
  const range = navigation.limits({domainFrom: 10000, domainTo: 3610000});
  assert.equal(navigation.timeAt(0, range), 10000);
  assert.equal(navigation.timeAt(navigation.steps, range), 3610000);
  assert.equal(navigation.timeAt(navigation.steps / 2, range), 1810000);
  assert.equal(navigation.position(1810000, range), navigation.steps / 2);
  assert.equal(navigation.timeAt(-1, range), 10000);
  assert.ok(range.minSteps >= 1);
});

test('handles preview independently and load only on commit', () => {
  class Element {
    constructor() { this.listeners = {}; this.attributes = {}; this.children = []; this.style = {}; }
    setAttribute(key, value) { this.attributes[key] = value; }
    append(...nodes) { this.children.push(...nodes); }
    replaceChildren(...nodes) { this.children = nodes; }
    addEventListener(key, callback) { this.listeners[key] = callback; }
    emit(key) { this.listeners[key]?.(); }
  }
  global.document = {createElement: () => new Element()};
  global.HeatLocale = {full: time => String(time)};
  try {
    const view = {from: 10000, to: 3610000, domainFrom: 10000, domainTo: 3610000};
    const moves = [];
    const nav = navigation.create(view, 'Température', (...args) => moves.push(args));
    const [, , track, , reset] = nav.children;
    const [, start, end] = track.children;
    start.value = String(navigation.steps / 4); start.emit('input');
    assert.equal(view.interacting, true);
    assert.equal(moves.length, 0);
    start.emit('change');
    assert.equal(view.interacting, false);
    assert.deepEqual(moves[0], [910000, 3610000, false]);
    end.value = String(navigation.steps / 2); end.emit('input'); end.emit('change');
    assert.deepEqual(moves[1], [910000, 1810000, false]);
    reset.onclick();
    assert.deepEqual(moves[2], [10000, 3610000, true]);
  } finally { delete global.document; delete global.HeatLocale; }
});

test('handles cannot cross', () => {
  class Element {
    constructor() { this.listeners = {}; this.children = []; this.style = {}; }
    setAttribute() {}
    append(...nodes) { this.children.push(...nodes); }
    addEventListener(key, callback) { this.listeners[key] = callback; }
  }
  global.document = {createElement: () => new Element()};
  global.HeatLocale = {full: String};
  try {
    const view = {from: 0, to: 10000, domainFrom: 0, domainTo: 10000};
    let result;
    const nav = navigation.create(view, 'Test', (...args) => { result = args; });
    const [, start, end] = nav.children[2].children;
    end.value = '500000'; start.value = '900000';
    start.listeners.input(); start.listeners.change();
    assert.ok(result[0] < result[1]);
    assert.ok(result[1] - result[0] >= 1000);
  } finally { delete global.document; delete global.HeatLocale; }
});
