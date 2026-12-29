'use strict';

const backupSections = [

  ['users', 'Utilisateurs'],
  ['quantities', 'Grandeurs'], ['profiles', 'Profils JSON'],
  ['lorawan_devices', 'Sondes LoRaWAN'],  ['lorawan_history', 'Historique LoRaWAN'], ['lorawan_mqtt', 'Configuration MQTT LoRaWAN'],
  ['zigbee_devices', 'Sondes Zigbee'], ['zigbee_history', 'Historique Zigbee'], ['zigbee_mqtt', 'Configuration MQTT Zigbee']
];

let backupFile = null, backupManifest = null, backupBusy = false;

/// Populates the given container with checkboxes for the given backup sections, using the given defaults.
function backupOptions(container, sections, defaults = []) {
  container.replaceChildren();
  for (const [key, label] of backupSections) {
    if (!Object.hasOwn(sections, key)) continue;
    const item = document.createElement('label'), box = document.createElement('input');
    item.className = 'check';
    box.type = 'checkbox'; box.value = key; box.checked = defaults.includes(key);
    const count = typeof sections[key] === 'number' ? ' · ' + new Intl.NumberFormat().format(sections[key]) : '';
    item.append(box, document.createTextNode(label + count));
    container.append(item);
  }
}

/// Returns the list of selected backup sections from the given container.
function backupSelection(container) {
  return [...container.querySelectorAll('input:checked')].map(box => box.value);
}

/// Updates the state of the backup buttons based on the current selections and busy state.
function updateBackupButtons() {
  $('#backup-create').disabled = backupBusy || !backupSelection($('#backup-create-sections')).length;
  $('#backup-restore').disabled = backupBusy || !backupManifest || !$('#backup-confirm').checked ||
    !backupSelection($('#backup-restore-sections')).length;
  $('#backup-file').disabled = backupBusy;
}

/// Sets the busy state of the backup operations, updating the UI accordingly.
function setBackupBusy(busy, message = '') {
  backupBusy = busy;
  $('#backup-status').textContent = message;
  document.querySelectorAll('#backups .backup-options input, #backup-confirm').forEach(box => { box.disabled = busy; });
  updateBackupButtons();
}

/// Uploads the given file to the server for inspection or restoration, returning the server's response.
async function backupUpload(path, file) {
  const response = await fetch('/api/backups/' + path, {
    method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: file
  });
  if (response.status === 401) location.reload();
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || 'Transfert impossible.');
  return result;
}

backupOptions($('#backup-create-sections'), Object.fromEntries(backupSections.map(([key]) => [key, true])), ['quantities', 'profiles', 'lorawan_devices', 'zigbee_devices']);
$('#backup-create-sections').addEventListener('change', updateBackupButtons);
$('#backup-restore-sections').addEventListener('change', updateBackupButtons);
$('#backup-confirm').onchange = updateBackupButtons;
$('#backup-file').onchange = action(async () => {
  backupFile = null; backupManifest = null;
  $('#backup-manifest').hidden = true; $('#backup-confirm').checked = false;
  $('#backup-status').textContent = ''; updateBackupButtons();
  await inspectBackup();
});

/// Handles the submission of the backup creation form, sending the selected sections to the server and triggering a download of the resulting backup file.
$('#backup-create-form').onsubmit = action(async () => {
  const sections = backupSelection($('#backup-create-sections'));
  if (backupBusy || !sections.length) return;
  setBackupBusy(true, 'Création de la sauvegarde…');
  try {
    const response = await fetch('/api/backups/create', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ sections })
    });
    if (response.status === 401) location.reload();
    if (!response.ok) {
      const error = await response.json(); throw new Error(error.error || 'Création impossible.');
    }
    const url = URL.createObjectURL(await response.blob()), link = document.createElement('a');
    link.href = url; link.download = 'heat-control-backup-' + new Date().toISOString().slice(0, 10) + '.jsonl';
    document.body.append(link); link.click(); link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
    setBackupBusy(false, 'Sauvegarde téléchargée.');
  } catch (error) { setBackupBusy(false, ''); throw error; }
});

/// Handles the inspection of the uploaded backup file, verifying its manifest and updating the UI accordingly.
async function inspectBackup() {
  const file = $('#backup-file').files[0];
  if (!file || backupBusy) return;
  if (file.size > 512 * 1024 * 1024) {
    $('#backup-file').value = '';
    throw new Error('Sauvegarde supérieure à 512 Mio.');
  }
  backupFile = null; backupManifest = null; $('#backup-manifest').hidden = true;
  $('#backup-confirm').checked = false;
  setBackupBusy(true, 'Lecture et vérification du manifeste…');
  try {
    const manifest = await backupUpload('inspect', file);
    backupFile = file; backupManifest = manifest;
    const date = new Date(manifest.created_utc);
    $('#backup-manifest-date').textContent = 'Sauvegarde du ' + HeatLocale.full(date) + ' · version ' + manifest.version;
    backupOptions($('#backup-restore-sections'), manifest.sections);
    $('#backup-manifest').hidden = false;
    setBackupBusy(false, 'Manifeste et intégrité vérifiés.');
  } catch (error) {
    $('#backup-file').value = '';
    setBackupBusy(false, ''); throw error;
  }
}

/// Handles the submission of the backup restoration form, sending the selected sections and the uploaded backup file to the server for restoration.
$('#backup-restore-form').onsubmit = action(async () => {
  const sections = backupSelection($('#backup-restore-sections'));
  if (backupBusy || !backupFile || !backupManifest || !sections.length || !$('#backup-confirm').checked) return;
  const query = new URLSearchParams();
  for (const section of sections) query.append('section', section);
  setBackupBusy(true, 'Restauration en cours. Gardez cette page ouverte…');
  try {
    await backupUpload('restore?' + query, backupFile);
    location.reload();
  } catch (error) { setBackupBusy(false, ''); throw error; }
});
updateBackupButtons();
