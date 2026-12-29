'use strict';
async function loadRecentMeasurements() {
  if (state.session?.role !== 'admin') return;
  const request = ++state.historyRequest;
  const params = new URLSearchParams({limit: '10'});
  for (const code of state.selectedCodes) params.append('code', code);
  for (const device of state.selectedDevices) params.append('device', device);
  const rows = state.selectedCodes.size && state.selectedDevices.size ? await api('measurements?' + params) : [];
  if (request !== state.historyRequest) return;
  const body = $('#history-rows'), fragment = document.createDocumentFragment();
  for (const row of rows) {
    const tr = document.createElement('tr');
    const date = document.createElement('td');
    const instant = new Date(row.timestamp_utc);
    date.textContent = Number.isNaN(instant.getTime()) ? row.timestamp_utc : HeatLocale.recent(instant);
    date.title = Number.isNaN(instant.getTime()) ? row.timestamp_utc : HeatLocale.full(instant);
    const device = document.createElement('td'), deviceLabel = document.createElement('span');
    deviceLabel.className = 'recent-device';
    const id = row.sensorId;
    const color = state.devices.find(d => d.sensorId === id)?.color;
    deviceLabel.append(deviceSwatch(color), document.createTextNode(row.device_name || id));
    device.append(deviceLabel);
    device.title = 'Identifiant : ' + id;
    const quantity = state.quantities.find(q => q.code === row.type);
    const type = document.createElement('td'), quantityLabel = document.createElement('span');
    quantityLabel.className = 'recent-quantity';
    quantityLabel.append(iconImage(quantity?.icon || 'other'), document.createTextNode(quantity?.label || row.type));
    type.append(quantityLabel);
    const value = document.createElement('td'); value.textContent = new Intl.NumberFormat('fr-FR', {maximumFractionDigits: 3}).format(row.value) + (quantity?.unit ? ' ' + quantity.unit : '');
    tr.append(date, device, type, value);
    fragment.append(tr);
  }
  if (!rows.length) {
    const tr = document.createElement('tr'), td = document.createElement('td');
    td.colSpan = 4;
    td.textContent = !state.selectedCodes.size || !state.selectedDevices.size ?
      'Sélectionnez une grandeur et une sonde.' : 'Aucune mesure pour cette sélection.';
    tr.append(td); fragment.append(tr);
  }
  body.replaceChildren(fragment);
}
function dashboardFilters() {
  const quantities = $('#chart-quantities'), devices = $('#chart-devices');
  quantities.replaceChildren(); devices.replaceChildren();
  for (const q of state.quantities) {
    const label = document.createElement('label'), box = document.createElement('input');
    box.type = 'checkbox'; box.checked = state.selectedCodes.has(q.code);
    box.onchange = action(async () => {
      resetChartVisibility();
      if (box.checked) state.selectedCodes.add(q.code); else state.selectedCodes.delete(q.code);
      await refreshMeasurementSelection();
    });
    label.append(box, iconImage(q.icon || 'other'), document.createTextNode(q.label));
    quantities.append(label);
  }
  for (const d of state.devices) {
    const label = document.createElement('label'), box = document.createElement('input');
    box.type = 'checkbox'; box.checked = state.selectedDevices.has(d.sensorId); box.value = d.sensorId;
    box.onchange = action(async () => {
      resetChartVisibility();
      if (box.checked) state.selectedDevices.add(d.sensorId); else state.selectedDevices.delete(d.sensorId);
      await refreshMeasurementSelection();
    });
    const name = document.createElement('span'); name.textContent = d.name || d.sensorId; name.title = d.sensorId;
    label.append(box, name); devices.append(label);
  }
  if (!state.devices.length) devices.textContent = 'Aucune sonde enregistrée.';
}
async function dashboard() {
  dashboardFilters();
  await refreshMeasurementSelection();
}
async function refreshMeasurementSelection() {
  await Promise.all([loadCharts(), loadRecentMeasurements()]);
}
async function reloadDashboard(renderResources = true) {
  if (state.session?.role === 'admin') {
    await Promise.all([reloadDevices(renderResources), reloadZigbeeDevices(renderResources), reloadQuantities(renderResources)]);
  } else {
    const data = await api('dashboard');
    state.devices = data.devices; state.quantities = data.quantities;
    const current = new Set(state.devices.map(d => d.sensorId));
    for (const id of current) if (!state.knownDevices.has(id)) state.selectedDevices.add(id);
    for (const id of state.selectedDevices) if (!current.has(id)) state.selectedDevices.delete(id);
    state.knownDevices = current;
  }
}
let dashboardUpdating = false;
async function updateDashboard() {
  if (dashboardUpdating) return;
  dashboardUpdating = true;
  try {
    const before = JSON.stringify([state.devices, state.quantities]);
    await reloadDashboard(false);
    if ($('#history').hidden) return;
    if (before !== JSON.stringify([state.devices, state.quantities])) dashboardFilters();
    await Promise.all([loadCharts(null, true), loadRecentMeasurements()]);
  } finally { dashboardUpdating = false; }
}
async function status() {
  await Promise.all([loadLorawanStatus(), loadZigbeeConnectionStatus()]);
}
let adminTab = 'mqtt';
async function loadHistoryStatistics() {
  const button = $('#refresh-statistics');
  if (button.disabled) return;
  button.disabled = true;
  $('#statistics-updated').textContent = 'Calcul des statistiques…';
  try {
    const data = await api('history/statistics');
    const number = new Intl.NumberFormat();
    const date = value => value ? HeatLocale.full(new Date(value)) : '—';
    $('#statistics-total').textContent = number.format(data.total);
    $('#statistics-lorawan').textContent = number.format(data.lorawan.count);
    $('#statistics-zigbee').textContent = number.format(data.zigbee.count);
    const rows = document.createDocumentFragment();
    for (const [label, group] of [['LoRaWAN', data.lorawan], ['Zigbee', data.zigbee]]) {
      for (const sensor of group.sensors) {
        const row = document.createElement('tr');
        for (const value of [label, sensor.name, number.format(sensor.count), date(sensor.first), date(sensor.last)]) {
          const cell = document.createElement('td'); cell.textContent = value; row.append(cell);
        }
        rows.append(row);
      }
    }
    if (!rows.childNodes.length) {
      const row = document.createElement('tr'), cell = document.createElement('td');
      cell.colSpan = 5; cell.textContent = 'Aucune sonde enregistrée.'; row.append(cell); rows.append(row);
    }
    $('#statistics-rows').replaceChildren(rows);
    $('#statistics-updated').textContent = 'Actualisé à ' + HeatLocale.full(new Date());
  } catch (error) {
    $('#statistics-updated').textContent = 'Calcul indisponible.';
    throw error;
  } finally { button.disabled = false; }
}
$('#refresh-statistics').onclick = action(loadHistoryStatistics);
async function showSection(tab) {
  // Only top-level sections are tabs. Chart views also use <section>.
  document.querySelectorAll('main > section').forEach(section => { section.hidden = section.id !== tab; });
  if (tab === 'history') { await reloadDashboard(); await dashboard(); }
  if (tab === 'devices') await Promise.all([reloadDevices(), reloadZigbeeDevices()]);
  if (tab === 'zigbee-mqtt') await loadZigbeeSettings();
  if (tab === 'quantities') await reloadQuantities();
  if (tab === 'profiles') await reloadProfiles();
  if (tab === 'export') await openExport();
  if (tab === 'users') await reloadUsers();
  if (tab === 'recording') await loadHistoryStatistics();
}
document.querySelectorAll('#main-nav button').forEach(button => button.onclick = action(async () => {
  const tab = button.dataset.tab;
  document.querySelectorAll('#main-nav button').forEach(b => {
    b.classList.toggle('active', b === button);
    if (b === button) b.setAttribute('aria-current', 'page'); else b.removeAttribute('aria-current');
  });
  $('#admin-nav').hidden = tab !== 'administration';
  await showSection(tab === 'administration' ? adminTab : tab);
}));
document.querySelectorAll('#admin-nav button').forEach(button => button.onclick = action(async () => {
  adminTab = button.dataset.adminTab;
  document.querySelectorAll('#admin-nav button').forEach(b => b.classList.toggle('active', b === button));
  await showSection(adminTab);
}));
$('#refresh').onclick = action(async () => { await reloadDashboard(); await dashboard(); });
$('#chart-period').onchange = action(async () => {
  resetChartVisibility();
  const custom = $('#chart-period').value === 'custom';
  $('#chart-custom-range').hidden = !custom;
  if (custom && !$('#chart-from').value) {
    const now = Date.now();
    $('#chart-from').value = HeatLocale.localInputValue(now - 86400000);
    $('#chart-to').value = HeatLocale.localInputValue(now);
  }
  chartWindow();
  resetChartWindows();
  await loadCharts();
});
for (const id of ['#chart-interval', '#chart-aggregation'])
  $(id).onchange = action(async () => { resetChartVisibility(); await loadCharts(); });
for (const id of ['#chart-from', '#chart-to'])
  $(id).onchange = action(async () => {
    chartWindow(); resetChartVisibility(); resetChartWindows(); await loadCharts();
  });
$('#chart-mode').onchange = () => { resetChartVisibility(); renderCharts(); };
function selectDevices(all) {
  resetChartVisibility();
  state.selectedDevices = new Set(all ? state.devices.map(d => d.sensorId) : []);
  dashboardFilters(); action(refreshMeasurementSelection)();
}
function selectQuantities(all) {
  resetChartVisibility();
  state.selectedCodes = new Set(all ? state.quantities.map(q => q.code) : []);
  dashboardFilters(); action(refreshMeasurementSelection)();
}
$('#quantities-all').onclick = () => selectQuantities(true);
$('#quantities-none').onclick = () => selectQuantities(false);
$('#devices-all').onclick = () => selectDevices(true);
$('#devices-none').onclick = () => selectDevices(false);

async function startSession(user) {
  state.session = user;
  const admin = user.role === 'admin';
  $('#login').hidden = true; $('#main-nav').hidden = false; $('#session-controls').hidden = false;
  $('#main-nav').classList.toggle('viewer-nav', !admin);
  $('#history').hidden = false; $('#recent-measures').hidden = !admin; $('#mqtt-badges').hidden = !admin;
  $('#session-name').textContent = user.username;
  $('#session-name').title = user.username;
  $('#session-role').textContent = admin ? 'Administrateur' : 'Utilisateur';
  $('#session-avatar').textContent = Array.from(user.username).slice(0, 2).join('').toLocaleUpperCase('fr-FR');
  document.querySelectorAll('#main-nav button').forEach(button => { button.hidden = !admin && button.dataset.tab !== 'history'; });
  if (admin) {
    await loadLorawanSettings();
    await reloadIcons(); await reloadProfiles(); await reloadQuantities(); await reloadDevices(); await reloadZigbeeDevices();
    await status();
  } else await reloadDashboard();
  await dashboard();
}
$('#login-form').onsubmit = action(async () => {
  const f = fields($('#login-form'));
  const user = await api('login', 'POST', {username: f.username.value.trim(), password: f.password.value});
  f.password.value = ''; await startSession(user);
});
const accountMenu = $('#account-menu');
document.addEventListener('pointerdown', event => {
  if (accountMenu.open && !accountMenu.contains(event.target)) accountMenu.open = false;
});
accountMenu.addEventListener('keydown', event => {
  if (event.key === 'Escape' && accountMenu.open) {
    event.preventDefault(); accountMenu.open = false; accountMenu.querySelector('summary').focus();
  }
});
$('#logout').onclick = async () => {
  const button = $('#logout'), error = $('#logout-error');
  button.disabled = true; error.hidden = true;
  try { await api('logout', 'POST', {}); location.reload(); }
  catch (e) { error.textContent = e.message; error.hidden = false; }
  finally { button.disabled = false; }
};
action(async () => {
  let user;
  try { user = await api('session'); } catch { return; }
  await startSession(user);
})();
setInterval(() => {
  if (state.session?.role === 'admin') status().catch(() => {});
}, 10000);
  setInterval(() => {
    if (state.session && !$('#history').hidden) updateDashboard().catch(() => {});
  }, 30000);
  setInterval(() => {
    if (state.session?.role === 'admin' && !$('#export').hidden) loadUsb().catch(() => {});
  }, 3000);
