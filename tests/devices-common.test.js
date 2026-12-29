'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../web/devices-common.js'), 'utf8');

test('device updates preserve choices, select new devices and remove missing ones', () => {
  const state = {devices: [], loraDevices: [], zigbeeDevices: [],
    selectedDevices: new Set(), knownDevices: new Set()};
  const context = vm.createContext({state});
  vm.runInContext(source, context);

  state.loraDevices = [{sensorId: 'l:1'}];
  state.zigbeeDevices = [{sensorId: 'z:2'}];
  context.mergeDevices();
  assert.deepEqual([...state.selectedDevices].sort(), ['l:1', 'z:2']);

  state.selectedDevices.delete('l:1');
  context.updateDashboardDevices([{sensorId: 'l:1'}, {sensorId: 'z:3'}]);
  assert.deepEqual([...state.selectedDevices], ['z:3']);
  assert.deepEqual([...state.knownDevices].sort(), ['l:1', 'z:3']);
});
