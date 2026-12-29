'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

test('quantity icon selector initializes lazily and can retry construction', async () => {
  const elements = new Map();
  const query = selector => {
    if (!elements.has(selector)) elements.set(selector, {addEventListener() {}, replaceChildren() {}});
    return elements.get(selector);
  };
  let attempts = 0, refreshes = 0;
  const values = [];
  class Selectbox {
    constructor() {
      if (++attempts === 1) throw new Error('Temporary initialization failure');
    }
    refresh() { ++refreshes; }
    setValue(value) { values.push(value); }
  }
  const context = vm.createContext({$: query, PrettySelectbox: Selectbox,
    state: {icons: []}, fields: () => ({code: {}}), action: fn => fn,
    Option: class {}, api: async () => [{id: 'other', label: 'Divers'}]});
  vm.runInContext(fs.readFileSync(path.join(__dirname, '../web/quantities.js'), 'utf8'), context);
  assert.equal(attempts, 0);
  await assert.rejects(context.reloadIcons(), /Temporary initialization failure/);
  await context.reloadIcons();
  await context.reloadIcons();
  assert.equal(attempts, 2);
  assert.equal(refreshes, 1);
  assert.deepEqual(values, ['other', 'other']);
});
