'use strict';

async function loadLorawanSettings() {
  const cfg = await api('lorawan/settings'), f = fields($('#mqtt-form'));
  for (const key of ['host', 'port', 'username', 'password', 'topic']) f[key].value = cfg[key] ?? '';
}
async function loadLorawanStatus() {
  try {
    const s = await api('lorawan/status');
    mqttBadge($('#status'), 'MQTT LoRaWAN', s);
    const last = s.last_message && new Date(s.last_message);
    const lastLabel = last && Number.isFinite(last.getTime()) ? HeatLocale.full(last) : s.last_message;
    $('#mqtt-detail').textContent = [s.error, lastLabel && 'Dernière historisation : ' + lastLabel].filter(Boolean).join(' · ');
  } catch { mqttBadge($('#status'), 'MQTT LoRaWAN', null); }
}
$('#mqtt-form').onsubmit = action(async () => {
  const f = fields($('#mqtt-form'));
  await api('lorawan/settings', 'PUT', {host: f.host.value.trim(), port: Number(f.port.value), username: f.username.value, password: f.password.value, topic: f.topic.value.trim()});
  notice('Paramètres MQTT LoRaWAN enregistrés.');
});
