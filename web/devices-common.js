'use strict';

// Select newly discovered devices while preserving existing user choices.
function updateDashboardDevices(devices) {
  state.devices = devices;
  const current = new Set(state.devices.map(d => d.sensorId));
  for (const id of current) if (!state.knownDevices.has(id)) state.selectedDevices.add(id);
  for (const id of state.selectedDevices) if (!current.has(id)) state.selectedDevices.delete(id);
  state.knownDevices = current;
}

function mergeDevices() {
  updateDashboardDevices([...state.loraDevices, ...state.zigbeeDevices]);
}

// Render the shared columns and actions; protocols provide their own extra columns and deletion flow.
function renderDeviceTable({body, devices, editingId = '', extra = () => [], edit, remove, columns, empty}) {
  body.replaceChildren();
  for (const device of devices) {
    const row = document.createElement('tr');
    row.classList.toggle('editing-device', device.sensorId === editingId);
    const name = document.createElement('th'); name.scope = 'row';
    const label = document.createElement('span'); label.className = 'device-name';
    label.append(deviceSwatch(device.color), document.createTextNode(device.name || device.sensorId));
    name.append(label); row.append(name);
    const profile = state.profiles.find(p => p.id === device.profile);
    for (const value of [device.sensorId, ...extra(device), profile?.name || device.profile, device.enabled ? 'Active' : 'Inactive']) {
      const cell = document.createElement('td'); cell.textContent = value; row.append(cell);
    }
    const actions = document.createElement('td'), modify = actionButton(), del = actionButton('danger');
    modify.textContent = 'Modifier'; modify.dataset.sensorId = device.sensorId;
    modify.setAttribute('aria-pressed', String(device.sensorId === editingId));
    modify.onclick = action(() => edit(device));
    del.textContent = 'Supprimer'; del.setAttribute('aria-label', 'Supprimer la sonde ' + (device.name || device.sensorId));
    del.onclick = action(() => remove(device));
    actions.append(modify, del); row.append(actions); body.append(row);
  }
  if (!devices.length) {
    const row = document.createElement('tr'), cell = document.createElement('td');
    cell.colSpan = columns; cell.textContent = empty; row.append(cell); body.append(row);
  }
}
