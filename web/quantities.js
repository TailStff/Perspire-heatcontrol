'use strict';

let creatingQuantity = false, editingQuantityCode = '';
function editQuantity(q, creating = false) {
  creatingQuantity = creating;
  editingQuantityCode = q?.code || '';
  const f = fields($('#quantity-form'));
  f.code.value = q?.code || ''; f.code.readOnly = !creating;
  $('#quantity-form-title').textContent = creating ? 'Créer une grandeur' : 'Modifier la grandeur';
  $('#save-quantity').textContent = creating ? 'Créer la grandeur' : 'Enregistrer la grandeur';
  f.label.value = q?.label || ''; f.unit.value = q?.unit || '';
  f.display_min.value = q?.display_min ?? ''; f.display_max.value = q?.display_max ?? '';
  f.display_max.setCustomValidity('');
  setQuantityIcon(q?.icon || 'other');
  closeIconPicker(); notice(''); renderQuantities();
  $('#quantity-dialog').showModal();
  (creating ? f.code : f.label).focus({ preventScroll: true });
}
let activeIcon = -1;

function setQuantityIcon(id) {
  const icon = state.icons.find(i => i.id === id) || state.icons.find(i => i.id === 'other');
  if (!icon) return;
  fields($('#quantity-form')).icon.value = icon.id;
  $('#icon-selected').replaceChildren(iconImage(icon.id), document.createTextNode(icon.label));
  for (const option of $('#icon-options').children)
    option.setAttribute('aria-selected', String(option.dataset.icon === icon.id));
}

function closeIconPicker() {
  $('#icon-options').hidden = true;
  $('#icon-select').setAttribute('aria-expanded', 'false');
  $('#icon-select').removeAttribute('aria-activedescendant');
  activeIcon = -1;
}

function activateIcon(index) {
  const options = [...$('#icon-options').children];
  if (!options.length) return;
  activeIcon = Math.max(0, Math.min(index, options.length - 1));
  options.forEach((option, i) => option.classList.toggle('is-active', i === activeIcon));
  $('#icon-select').setAttribute('aria-activedescendant', options[activeIcon].id);
  options[activeIcon].scrollIntoView({block: 'nearest'});
}

function openIconPicker() {
  if (!state.icons.length) return;
  const picker = $('#icon-picker'), button = $('#icon-select'), options = $('#icon-options');
  const bounds = $('#quantity-dialog').getBoundingClientRect();
  const anchor = picker.getBoundingClientRect();
  const below = bounds.bottom - anchor.bottom - 8, above = anchor.top - bounds.top - 8;
  const opensUp = below < 230 && above > below;
  picker.classList.toggle('opens-up', opensUp);
  options.style.maxHeight = Math.max(40, Math.min(230, opensUp ? above : below)) + 'px';
  options.hidden = false;
  button.setAttribute('aria-expanded', 'true');
  const index = state.icons.findIndex(i => i.id === fields($('#quantity-form')).icon.value);
  activateIcon(Math.max(0, index));
}

function chooseIcon(index) {
  if (state.icons[index]) setQuantityIcon(state.icons[index].id);
  closeIconPicker();
  $('#icon-select').focus({preventScroll: true});
}

$('#icon-select').onclick = () => {
  if ($('#icon-options').hidden) openIconPicker(); else closeIconPicker();
};
$('#icon-select').addEventListener('keydown', event => {
  const open = !$('#icon-options').hidden;
  if (event.key === 'Tab') { closeIconPicker(); return; }
  if (event.key === 'Escape' && open) {
    event.preventDefault(); closeIconPicker(); return;
  }
  if (['Enter', ' '].includes(event.key)) {
    event.preventDefault();
    if (open) chooseIcon(activeIcon); else openIconPicker();
    return;
  }
  if (['ArrowDown', 'ArrowUp', 'Home', 'End'].includes(event.key)) {
    event.preventDefault();
    if (!open) openIconPicker();
    else if (event.key === 'Home') activateIcon(0);
    else if (event.key === 'End') activateIcon(state.icons.length - 1);
    else activateIcon(activeIcon + (event.key === 'ArrowDown' ? 1 : -1));
    return;
  }
  if (event.key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
    const normalize = s => s.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
    const index = state.icons.findIndex(i => normalize(i.label).startsWith(normalize(event.key)));
    if (index >= 0) {
      event.preventDefault();
      if (!open) openIconPicker();
      activateIcon(index);
    }
  }
});
$('#icon-select').addEventListener('blur', closeIconPicker);
document.addEventListener('pointerdown', event => {
  if (!$('#icon-picker').contains(event.target)) closeIconPicker();
});

async function reloadIcons() {
  state.icons = await api('icons');
  const options = $('#icon-options');
  options.replaceChildren();
  state.icons.forEach((icon, index) => {
    const option = document.createElement('div');
    option.id = 'icon-option-' + index;
    option.dataset.icon = icon.id;
    option.setAttribute('role', 'option');
    option.setAttribute('aria-selected', 'false');
    option.append(iconImage(icon.id), document.createTextNode(icon.label));
    option.onpointerdown = event => event.preventDefault();
    option.onclick = () => chooseIcon(index);
    options.append(option);
  });
  setQuantityIcon('other');
}
function renderQuantities() {
  const el = $('#quantity-rows'); el.replaceChildren();
  for (const q of state.quantities) {
    const row = document.createElement('tr'); row.classList.toggle('editing-quantity', q.code === editingQuantityCode);
    const code = document.createElement('th'); code.scope = 'row'; code.textContent = q.code; row.append(code);
    for (const value of [q.label + (q.documented ? '' : ' (à documenter)'), q.unit || '—']) {
      const cell = document.createElement('td'); cell.textContent = value; row.append(cell);
    }
    const icon = document.createElement('td'), iconLabel = document.createElement('span');
    iconLabel.className = 'quantity-table-icon';
    iconLabel.append(iconImage(q.icon || 'other'), document.createTextNode(state.icons.find(i => i.id === q.icon)?.label || 'Divers'));
    icon.append(iconLabel); row.append(icon);
    const bounds = document.createElement('td');
    bounds.textContent = q.display_min == null && q.display_max == null ? 'Automatique' :
      (q.display_min ?? 'Auto') + ' à ' + (q.display_max ?? 'Auto');
    row.append(bounds);
    const cell = document.createElement('td'), button = actionButton();
    button.textContent = 'Modifier'; button.dataset.quantityCode = q.code;
    button.setAttribute('aria-pressed', String(q.code === editingQuantityCode));
    button.onclick = () => editQuantity(q); cell.append(button); row.append(cell); el.append(row);
  }
  if (!state.quantities.length) {
    const row = document.createElement('tr'), cell = document.createElement('td');
    cell.colSpan = 6; cell.textContent = 'Aucune grandeur enregistrée.'; row.append(cell); el.append(row);
  }
}
$('#new-quantity').onclick = () => editQuantity(null, true);
$('#cancel-quantity').onclick = () => $('#quantity-dialog').close();
$('#quantity-dialog').addEventListener('close', () => {
  const previous = editingQuantityCode; editingQuantityCode = ''; creatingQuantity = false;
  closeIconPicker(); renderQuantities();
  $('#quantity-dialog .dialog-notice').hidden = true;
  const button = [...$('#quantity-rows').querySelectorAll('button')].find(b => b.dataset.quantityCode === previous);
  (button || $('#new-quantity')).focus();
});
fields($('#quantity-form')).code.oninput = event => {
  if (creatingQuantity) event.target.value = event.target.value.toUpperCase();
};
async function reloadQuantities(render = true) {
  state.quantities = await api('quantities');
  if (render) renderQuantities();
}

$('#quantity-form').onsubmit = action(async () => {

  $('#save-quantity').disabled = true;

  try {
    const f = fields($('#quantity-form'));

    /// Validates the input fields for creating or editing a quantity, ensuring that the code is provided, unique if creating, and that the display minimum and maximum values are valid numbers with the minimum less than the maximum.
    if (!f.code.value)
      throw new Error('Renseignez le code de la grandeur.');

    if (creatingQuantity && state.quantities.some(q => q.code === f.code.value.trim()))
      throw new Error('Ce code de grandeur existe déjà.');

    const minimum = f.display_min.value === '' ? null : f.display_min.valueAsNumber;
    const maximum = f.display_max.value === '' ? null : f.display_max.valueAsNumber;
    if ((minimum !== null && !Number.isFinite(minimum)) || (maximum !== null && !Number.isFinite(maximum)) || (minimum !== null && maximum !== null && minimum >= maximum))
      throw new Error('Le minimum doit être inférieur au maximum et les bornes doivent être des nombres finis.');

    /// Constructs a quantity object with the provided code, label, unit, icon, and display bounds, then sends it to the server via an API call to create or update the quantity. After the operation, it reloads the quantities, closes the dialog, and displays a notice indicating that the quantity has been saved.
    const q = {
      code: f.code.value.trim(), label: f.label.value.trim(), unit: f.unit.value.trim(), icon: f.icon.value,
      display_min: minimum, display_max: maximum
    };

    await api('quantities', creatingQuantity ? 'POST' : 'PUT', q);
    await reloadQuantities();
    editingQuantityCode = q.code; $('#quantity-dialog').close();
    notice('Grandeur sauvegardée.');
  }
  finally {

    $('#save-quantity').disabled = false;
  }
});
