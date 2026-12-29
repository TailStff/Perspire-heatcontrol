'use strict';

let editingDeviceId = '';
function editDevice(d) {
  editingDeviceId = d?.sensorId || '';
  const f = fields($('#device-form'));
  f.sensorId.value = d?.sensorId || 'l:'; f.sensorId.readOnly = !!d;
  f.name.value = d?.name || ''; f.profile.value = d?.profile || state.profiles[0]?.id || '';
  f.enabled.checked = d?.enabled ?? true;
  f.color.value = d?.color || HeatCharts.suggestColor(state.devices);
  $('#device-form-title').textContent = d ? 'Modifier la sonde LoRaWAN' : 'Créer une sonde LoRaWAN';
  $('#save-device').textContent = d ? 'Enregistrer la sonde' : 'Créer la sonde';
  renderDevices();
  $('#device-dialog').showModal();
  (d ? f.name : f.sensorId).focus({preventScroll: true});
}
function closeDeviceEditor() {
  $('#device-dialog').close();
}
$('#device-dialog').addEventListener('close', () => {
  const previous = editingDeviceId;
  editingDeviceId = ''; renderDevices();
  const button = [...$('#device-rows').querySelectorAll('button')].find(b => b.dataset.sensorId === previous);
  (button || $('#new-device')).focus();
});
function renderDevices() {
  renderDeviceTable({body: $('#device-rows'), devices: state.loraDevices, editingId: editingDeviceId,
    edit: editDevice, remove: openDeviceDeletion, columns: 5, empty: 'Aucune sonde LoRaWAN enregistrée.'});
}
async function reloadDevices(render = true) {
  state.loraDevices = await api('lorawan/devices');
  mergeDevices();
  if (render) renderDevices();
}
$('#new-device').onclick = () => editDevice(null);
$('#cancel-device').onclick = closeDeviceEditor;
let pendingDeviceDeletion = '';
async function loadDeviceDeletionInfo(sensorId) {
  const info = await api('lorawan/devices/deletion-info?' + new URLSearchParams({sensorId}));
  if (pendingDeviceDeletion !== sensorId || !$('#device-delete-dialog').open) return;
  const hasHistory = info.measurement_count > 0;
  $('#device-delete-history-label').hidden = !hasHistory;
  $('#device-delete-history').checked = false;
  $('#confirm-device-delete').disabled = hasHistory;
  const description = $('#device-delete-description');
  description.textContent = description.dataset.name + (hasHistory
    ? ' possède ' + new Intl.NumberFormat().format(info.measurement_count) + ' mesure(s). La suppression de son historique est définitive.'
    : ' ne possède aucune mesure historique.');
}
async function openDeviceDeletion(device) {
  pendingDeviceDeletion = device.sensorId;
  const description = $('#device-delete-description');
  description.dataset.name = device.name || device.sensorId;
  description.textContent = 'Vérification de l’historique…';
  $('#device-delete-history-label').hidden = true;
  $('#device-delete-history').checked = false;
  $('#confirm-device-delete').disabled = true;
  $('#device-delete-dialog').showModal();
  await loadDeviceDeletionInfo(device.sensorId);
}
$('#device-delete-history').onchange = () => {
  $('#confirm-device-delete').disabled = !$('#device-delete-history').checked;
};
$('#cancel-device-delete').onclick = () => $('#device-delete-dialog').close();
$('#device-delete-dialog').addEventListener('close', () => { pendingDeviceDeletion = ''; });
$('#device-delete-form').onsubmit = action(async () => {
  const sensorId = pendingDeviceDeletion, confirmButton = $('#confirm-device-delete');
  if (!sensorId || confirmButton.disabled) return;
  confirmButton.disabled = true;
  try {
    await api('lorawan/devices/delete', 'POST', {sensorId, delete_history: $('#device-delete-history').checked});
  } catch (error) {
    await loadDeviceDeletionInfo(sensorId);
    throw error;
  }
  $('#device-delete-dialog').close();
  await reloadDevices();
  await dashboard();
  notice('Sonde supprimée.');
});
$('#device-form').onsubmit = action(async () => {
  const f = fields($('#device-form'));
  const d = {sensorId: f.sensorId.value.trim().toLowerCase(), name: f.name.value.trim(), profile: f.profile.value,
    enabled: f.enabled.checked, color: f.color.value};
  if (!editingDeviceId && state.devices.some(device => device.sensorId === d.sensorId))
    throw new Error('Une sonde utilise déjà cet identifiant.');
  await api('lorawan/devices', 'PUT', d); await reloadDevices(); closeDeviceEditor(); notice('Sonde enregistrée.');
});
