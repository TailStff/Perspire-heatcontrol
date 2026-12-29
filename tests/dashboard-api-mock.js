'use strict';
// Browser regression fixture for the dashboard tab lifecycle.
window.fetch = async input => {
  const url = new URL(input, location.href);
  const route = url.pathname.replace('/api/', '');
  const device = {sensorId: 'l:a840411e1e5b6cb1', name: 'Salon', color: '#176b87', profile: 'LHT52', enabled: true};
  const quantity = {code: 'TMP', label: 'Température', unit: '°C', icon: 'temperature'};
  const humidity = {code: 'HR', label: 'Humidité relative', unit: '%HR', icon: 'humidity'};
  const from = url.searchParams.get('from'), to = url.searchParams.get('to');
  const values = {
    session: {username: 'admin', role: 'admin'}, 'lorawan/settings': {},
    icons: [{id: 'temperature', label: 'Température'}, {id: 'humidity', label: 'Humidité'}, {id: 'other', label: 'Divers'}],
    profiles: [{id: 'TEST', name: 'Profil test', mappings: [{path: '/temperature', code: 'TMP'}]}],
    'lorawan/devices': [device], 'zigbee/devices': [],
    'zigbee/discovered': [{sensorId: 'z:00124b0000000001', topic: 'salon/sonde'}],
    'zigbee/settings': {host: '127.0.0.1', port: 1883, topic: 'zigbee2mqtt'},
    'zigbee/status': {connected: window.zigbeeConnected ?? true}, quantities: [quantity, humidity], 'lorawan/status': {connected: true}, measurements: [],
    'history/statistics': {total: 3, lorawan: {count: 2, sensors: [{name: 'Salon', count: 2}]},
      zigbee: {count: 1, sensors: [{name: 'Bureau', count: 1}]}},
    series: {code: url.searchParams.get('code'), from, to, interval: 60, series: [{sensorId: device.sensorId, name: device.name,
      points: [{timestamp: from, value: 21, count: 1, first_sample: from, last_sample: from}],
      previous: null, next: null}]}
  };
  if (route === 'series' && window.emptyWindow) {
    values.series.series[0].points = [];
    values.series.series[0].previous = {timestamp: new Date(Date.parse(from) - 60000).toISOString(), value: 20};
    values.series.series[0].next = {timestamp: new Date(Date.parse(to) + 60000).toISOString(), value: 22};
  }
  return new Response(JSON.stringify(values[route] ?? []), {headers: {'Content-Type': 'application/json'}});
};
