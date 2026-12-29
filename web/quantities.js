'use strict';

let creatingQuantity = false, editingQuantityCode = '', quantityIconSelect = null;
function editQuantity(q, creating = false) {
  creatingQuantity = creating;
  editingQuantityCode = q?.code || '';
  const f = fields($('#quantity-form'));
  f.code.value = q?.code || ''; f.code.readOnly = !creating;
  $('#quantity-form-title').textContent = creating ? 'Créer une grandeur' : 'Modifier la grandeur';
  $('#save-quantity').textContent = creating ? 'Créer la grandeur' : 'Enregistrer la grandeur';
  f.label.value = q?.label || ''; f.unit.value = q?.unit || '';
  f.display_min.value = q?.display_min ?? ''; f.display_max.value = q?.display_max ?? '';
  setQuantityIcon(q?.icon || 'other');
  getQuantityIconSelect().close(); notice(''); renderQuantities();
  $('#quantity-dialog').showModal();
  (creating ? f.code : f.label).focus({ preventScroll: true });
}
// Create the control only when the options or editor are needed. A failed
// construction can be retried without leaving an uninitialized binding.
function getQuantityIconSelect() {
  if (!quantityIconSelect) {
    quantityIconSelect = new PrettySelectbox($('#quantity-icon'), {
      placement: 'auto', labelledBy: 'icon-label',
      renderOption: option => {
        const content = document.createDocumentFragment();
        content.append(iconImage(option.value), document.createTextNode(option.label));
        return content;
      }
    });
  }
  return quantityIconSelect;
}

function setQuantityIcon(id) {
  const icon = state.icons.find(i => i.id === id) || state.icons.find(i => i.id === 'other');
  if (icon) getQuantityIconSelect().setValue(icon.id);
}

async function reloadIcons() {
  state.icons = await api('icons');
  $('#quantity-icon').replaceChildren(...state.icons.map(icon => new Option(icon.label, icon.id)));
  if (quantityIconSelect) quantityIconSelect.refresh();
  else getQuantityIconSelect();
  setQuantityIcon('other');
}
function renderQuantities() {
  const el = $('#quantity-rows'); el.replaceChildren();
  for (const q of state.quantities) {
    const row = document.createElement('tr'); row.classList.toggle('editing-quantity', q.code === editingQuantityCode);
    const code = document.createElement('th'); code.scope = 'row'; code.textContent = q.code; row.append(code);
    for (const value of [q.label, q.unit || '—']) {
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
  quantityIconSelect?.close(); renderQuantities();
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
