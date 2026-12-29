'use strict';

function exportFilters() {
  const groups = [
    {target: '#export-quantities', rows: state.quantities, selected: state.exportCodes, key: 'code'},
    {target: '#export-sensors', rows: state.devices, selected: state.exportDevices, key: 'sensorId'}
  ];
  for (const group of groups) {
    const container = $(group.target); container.replaceChildren();
    const valid = new Set(group.rows.map(row => row[group.key]));
    for (const id of group.selected) if (!valid.has(id)) group.selected.delete(id);
    for (const row of group.rows) {
      const label = document.createElement('label'), box = document.createElement('input');
      box.type = 'checkbox'; box.checked = group.selected.has(row[group.key]);
      box.onchange = () => {
        if (box.checked) group.selected.add(row[group.key]); else group.selected.delete(row[group.key]);
        updateExportButton();
      };
      label.append(box);
      if (row.icon) label.append(iconImage(row.icon));
      label.append(document.createTextNode(row.name || row.label || row[group.key]));
      container.append(label);
    }
    if (!group.rows.length) container.textContent = 'Aucun élément disponible.';
  }
  updateExportButton();
}
function updateExportButton() {
  const device = state.usb.find(d => d.id === state.usbId);
  $('#start-export').disabled = state.exporting || !device?.available || device.busy ||
    !state.exportCodes.size || !state.exportDevices.size;
  for (const row of $('#usb-devices').querySelectorAll('.usb-device')) {
    const selected = row.dataset.id === state.usbId;
    row.classList.toggle('selected', selected);
    const info = state.usb.find(d => d.id === row.dataset.id);
    row.querySelector('input').checked = selected;
    row.querySelector('input').disabled = state.exporting || !info?.available || !!info?.busy;
    const eject = row.querySelector('button');
    if (eject) eject.disabled = state.exporting || !!info?.busy;
  }
}
function usbPresentation(device) {
  const status = device.state || (device.busy ? 'busy' : !device.available ? 'unavailable' :
    device.managed ? 'managed' : device.mounted ? 'mounted' : 'detected');
  const states = {
    busy: ['Export en cours', 'Écriture sur la clé. Ne pas la retirer.'],
    blocked: ['Montage non autorisé', 'Le montage est réservé au système ou ne peut pas être vérifié.'],
    unsupported: ['Format non pris en charge', 'Utilisez une clé FAT, exFAT ou ext2/3/4 compatible.'],
    read_only: ['Lecture seule', 'Le support monté ne permet pas l’écriture.'],
    managed: ['Montée', 'Montée par Heat Control. Éjection disponible.'],
    mounted: ['Montée ailleurs', 'Utilisez le système pour éjecter ce support.'],
    detected: ['Détectée', 'Montage automatique au démarrage de l’export.'],
    unavailable: ['Indisponible', 'Format non pris en charge ou montage non autorisé.']
  };
  return {status: states[status] ? status : 'unavailable', text: (states[status] || states.unavailable)[0],
    detail: (states[status] || states.unavailable)[1]};
}
function renderUsb(result) {
  const container = $('#usb-devices'); container.replaceChildren();
  state.usb = result.devices || [];
  if (!state.usb.some(d => d.id === state.usbId && d.available)) state.usbId = '';
  if (!state.usbId && state.usb.length === 1 && state.usb[0].available && !state.usb[0].busy)
    state.usbId = state.usb[0].id;
  if (!result.available || !state.usb.length) {
    const empty = document.createElement('p'); empty.className = 'usb-empty';
    empty.textContent = !result.available ? 'Détection USB indisponible. Vérifiez le service USB du Dragino.' :
      'Aucune clé USB détectée. Insérez une clé pour continuer.';
    container.append(empty);
  }
  for (const d of state.usb) {
    const row = document.createElement('div'); row.className = 'usb-device'; row.dataset.id = d.id;
    const label = document.createElement('label'); label.className = 'usb-choice';
    const radio = document.createElement('input');
    radio.type = 'radio'; radio.name = 'usb-target'; radio.checked = state.usbId === d.id;
    radio.disabled = !d.available || d.busy || state.exporting;
    radio.onchange = () => { state.usbId = d.id; updateExportButton(); };
    const presentation = usbPresentation(d), identity = document.createElement('span');
    identity.className = 'usb-identity';
    const name = document.createElement('strong'); name.textContent = d.label;
    const info = document.createElement('small');
    info.textContent = [d.filesystem || 'Format inconnu', d.device && '/dev/' + d.device].filter(Boolean).join(' · ');
    identity.append(name, info);
    const badge = document.createElement('span'); badge.className = 'usb-badge usb-' + presentation.status;
    badge.textContent = presentation.text;
    label.append(radio, identity, badge);
    row.append(label);
    const detail = document.createElement('p'); detail.className = 'usb-detail'; detail.textContent = presentation.detail;
    row.append(detail);
    if (d.managed) {
      const eject = actionButton(); eject.textContent = 'Éjecter';
      eject.disabled = d.busy || state.exporting;
      eject.onclick = action(async () => {
        await api('usb/eject', 'POST', {id: d.id});
        $('#export-result').textContent = 'Clé éjectée. Vous pouvez la retirer.';
        await loadUsb();
      });
      row.append(eject);
    }
    container.append(row);
  }
  updateExportButton();
}
async function loadUsb() {
  if (state.usbLoading) return;
  state.usbLoading = true;
  try {
    const result = await api('usb');
    // Keep the controls stable while the detected devices are unchanged.
    const signature = JSON.stringify(result);
    if (signature !== state.usbSignature) {
      state.usbSignature = signature; renderUsb(result);
    }
  } catch (error) {
    state.usbSignature = '';
    renderUsb({available: false, devices: []});
    throw error;
  } finally { state.usbLoading = false; }
}
async function openExport() {
  await Promise.all([reloadDevices(), reloadZigbeeDevices(), reloadQuantities()]);
  exportFilters(); await loadUsb();
}
function selectExport(group, all) {
  const selected = group === 'codes' ? state.exportCodes : state.exportDevices;
  selected.clear();
  if (all) for (const row of (group === 'codes' ? state.quantities : state.devices))
    selected.add(group === 'codes' ? row.code : row.sensorId);
  exportFilters();
}
$('#export-quantities-all').onclick = () => selectExport('codes', true);
$('#export-quantities-none').onclick = () => selectExport('codes', false);
$('#export-sensors-all').onclick = () => selectExport('devices', true);
$('#export-sensors-none').onclick = () => selectExport('devices', false);
$('#start-export').onclick = action(async () => {
  if (state.exporting || !state.usbId) return;
  state.exporting = true; updateExportButton();
  $('#export-result').textContent = 'Export en cours. Ne retirez pas la clé.';
  try {
    const result = await api('usb/export', 'POST', {id: state.usbId, codes: [...state.exportCodes], devices: [...state.exportDevices]});
    const target = state.usb.find(d => d.id === state.usbId);
    $('#export-result').textContent = 'Export terminé dans heat-control-exports/' + result.file +
      (target?.managed ? '. Utilisez Éjecter avant de retirer la clé.' : '. Éjectez la clé depuis le système.');
  } catch (e) {
    $('#export-result').textContent = 'Export échoué · ' + e.message;
    throw e;
  } finally {
    state.exporting = false; state.usbSignature = ''; await loadUsb().catch(() => {});
    updateExportButton();
  }
});
