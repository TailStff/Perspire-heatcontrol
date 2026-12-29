'use strict';

function actionButton(variant = '') {
  const button = document.createElement('button');
  button.type = 'button'; button.className = 'btn' + (variant ? ' btn-' + variant : '');
  return button;
}
function iconImage(id) {
  const image = document.createElement('img');
  image.className = 'quantity-icon';
  image.src = '/icons/' + id + '.svg';
  image.alt = '';
  return image;
}
function deviceSwatch(color) {
  const swatch = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  swatch.setAttribute('viewBox', '0 0 16 16');
  swatch.setAttribute('width', '16'); swatch.setAttribute('height', '16');
  swatch.setAttribute('aria-hidden', 'true');
  const circle = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
  circle.setAttribute('cx', '8'); circle.setAttribute('cy', '8'); circle.setAttribute('r', '6');
  circle.setAttribute('fill', /^#[0-9a-f]{6}$/i.test(color || '') ? color : '#8797a5');
  swatch.append(circle);
  return swatch;
}
function mqttBadge(element, label, status) {
  const known = typeof status?.connected === 'boolean';
  const text = label + ' · ' + (known ? (status.connected ? 'connecté' : 'déconnecté') : 'état indisponible');
  if (element.textContent !== text) element.textContent = text;
  element.classList.toggle('ok', known && status.connected);
  element.classList.toggle('unknown', !known);
  element.title = status?.error || 'État de la connexion au broker MQTT';
}

