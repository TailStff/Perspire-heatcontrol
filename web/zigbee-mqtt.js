'use strict';

async function loadZigbeeSettings() {
  const cfg = await api('zigbee/settings'), f = fields($('#zigbee-mqtt-form'));
  for (const key of ['host', 'port', 'username', 'password', 'topic']) f[key].value = cfg[key] ?? '';
  const status = await api('zigbee/status');
  mqttBadge($('#zigbee-status'), 'MQTT Zigbee', status);
  $('#zigbee-mqtt-detail').textContent = [status.connected ? 'Broker connecté' : 'Broker déconnecté', status.error].filter(Boolean).join(' · ');
}
$('#zigbee-mqtt-form').onsubmit = action(async () => {
  const f = fields($('#zigbee-mqtt-form'));
  await api('zigbee/settings', 'PUT', {host: f.host.value.trim(), port: Number(f.port.value),
    username: f.username.value, password: f.password.value, topic: f.topic.value.trim()});
  await loadZigbeeSettings(); notice('Configuration MQTT Zigbee enregistrée.');
});
async function loadZigbeeConnectionStatus() {
  try { mqttBadge($('#zigbee-status'), 'MQTT Zigbee', await api('zigbee/status')); }
  catch { mqttBadge($('#zigbee-status'), 'MQTT Zigbee', null); }
}
