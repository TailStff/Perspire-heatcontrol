'use strict';
const $ = s => document.querySelector(s);
const state = {profiles: [], devices: [], loraDevices: [], zigbeeDevices: [], quantities: [], icons: [],
  session: null, users: [],
  selectedCodes: new Set(['TMP','HR']), selectedDevices: new Set(), knownDevices: new Set(),
  chartData: new Map(), chartViews: new Map(), hiddenChartDevices: new Map(), historyRequest: 0, exportCodes: new Set(), exportDevices: new Set(),
  usb: [], usbId: '', exporting: false, usbLoading: false};
const notice = (message, error = false) => {
  const el = $('#notice');
  document.querySelectorAll('.dialog-notice').forEach(item => { item.hidden = true; item.textContent = ''; });
  const dialogNotice = error && document.querySelector('dialog[open] .dialog-notice');
  if (dialogNotice) {
    el.hidden = true; dialogNotice.textContent = message; dialogNotice.hidden = false; return;
  }
  el.textContent = message;
  el.className = error ? 'error' : '';
  el.hidden = !message;
};
async function api(path, method = 'GET', body) {
  const options = {method, headers: {}};
  if (method !== 'GET') {
    options.headers['Content-Type'] = 'application/json';
    options.body = JSON.stringify(body ?? {});
  }
  const response = await fetch('/api/' + path, options);
  const result = await response.json();
  if (response.status === 401 && state.session) location.reload();
  if (!response.ok) throw new Error(result.error || 'Erreur HTTP ' + response.status);
  return result;
}
function action(fn) {
  return async event => {
    if (event) event.preventDefault();
    try { notice(''); await fn(event); } catch (e) { notice(e.message, true); }
  };
}
const fields = form => form.elements;
