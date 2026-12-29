'use strict';

let editingZigbee = '', discoveredZigbee = [];

async function reloadZigbeeDevices(render = true) {
  state.zigbeeDevices = await api('zigbee/devices');
  mergeDevices();
  if (render) renderZigbeeDevices();
}
function renderZigbeeDevices() {
  renderDeviceTable({body: $('#zigbee-rows'), devices: state.zigbeeDevices, editingId: editingZigbee,
    extra: device => [device.topic], edit: editZigbee, columns: 6, empty: 'Aucune sonde Zigbee enregistrée.',
    remove: async device => {
      if (!confirm('Supprimer la sonde « ' + device.name + ' » et tout son historique ? Cette action est irréversible.')) return;
      await api('zigbee/devices/delete', 'POST', {sensorId: device.sensorId, delete_history: true});
      await reloadZigbeeDevices(); notice('Sonde Zigbee supprimée.');
    }});
}
async function editZigbee(d) {
  editingZigbee = d?.sensorId || '';
  const f = fields($('#zigbee-form'));
  f.sensorId.value = d?.sensorId || 'z:'; f.sensorId.readOnly = !!d;
  f.name.value = d?.name || ''; f.topic.value = d?.topic || '';
  f.enabled.checked = d?.enabled ?? true;
  f.color.value = d?.color || HeatCharts.suggestColor(state.devices);
  f.profile.replaceChildren();
  f.profile.add(new Option('Choisir un profil', ''));
  for (const p of state.profiles) f.profile.add(new Option(p.name, p.id));
  f.profile.value = d?.profile || '';
  $('#zigbee-title').textContent = d ? 'Modifier la sonde Zigbee' : 'Créer une sonde Zigbee';
  $('#save-zigbee').textContent = d ? 'Enregistrer la sonde' : 'Créer la sonde';
  updateZigbeeProfile();
  const select = $('#zigbee-discovered');
  select.replaceChildren(new Option('Sélectionner une sonde', ''));
  try { discoveredZigbee = await api('zigbee/discovered'); }
  catch { discoveredZigbee = []; }
  for (const item of discoveredZigbee) {
    if (d && item.sensorId !== d.sensorId) continue;
    select.add(new Option(item.topic + ' · ' + item.sensorId, item.sensorId));
  }
  select.disabled = !select.options.length || select.options.length === 1;
  notice(''); $('#zigbee-dialog').showModal(); (d ? f.name : f.sensorId).focus({preventScroll: true});
}
function updateZigbeeProfile() {
  const id = fields($('#zigbee-form')).profile.value;
  const profile = state.profiles.find(p => p.id === id);
  $('#zigbee-profile-preview').textContent = profile ?
    profile.mappings.map(m => m.path + ' → ' + m.code).join(' · ') || 'Ce profil ne contient aucune correspondance.' :
    state.profiles.length ? 'Sélectionnez le profil correspondant au message Zigbee.' :
      'Créez un profil dans Administration → Profils JSON.';
}
fields($('#zigbee-form')).profile.onchange = updateZigbeeProfile;
$('#zigbee-discovered').onchange = () => {
  const item = discoveredZigbee.find(d => d.sensorId === $('#zigbee-discovered').value);
  if (!item) return;
  const f = fields($('#zigbee-form'));
  f.sensorId.value = item.sensorId; f.topic.value = item.topic;
  if (!f.name.value) f.name.value = item.topic;
};
$('#new-zigbee').onclick = action(() => editZigbee(null));
$('#cancel-zigbee').onclick = () => $('#zigbee-dialog').close();
$('#zigbee-dialog').addEventListener('close', () => {
  editingZigbee = ''; $('#new-zigbee').focus();
});
$('#zigbee-form').onsubmit = action(async () => {
  const f = fields($('#zigbee-form'));
  const sensorId = f.sensorId.value.trim().toLowerCase();
  if (!editingZigbee && state.zigbeeDevices.some(d => d.sensorId === sensorId))
    throw new Error('Cet identifiant Zigbee est déjà enregistré.');
  if (!f.profile.value) throw new Error('Sélectionnez un profil JSON.');
  await api('zigbee/devices', 'PUT', {sensorId, name: f.name.value.trim(), topic: f.topic.value.trim(),
    color: f.color.value, enabled: f.enabled.checked, profile: f.profile.value});
  await reloadZigbeeDevices(); $('#zigbee-dialog').close(); notice('Sonde Zigbee enregistrée.');
});
