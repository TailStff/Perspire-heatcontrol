'use strict';

let mappingPickerSequence = 0, activeMappingPicker = null;
document.addEventListener('pointerdown', event => {
  if (activeMappingPicker && !activeMappingPicker.element.contains(event.target)) activeMappingPicker.close();
});
function quantityPicker(initialCode = '') {
  const element = document.createElement('div'); element.className = 'mapping-quantity-picker';
  const code = document.createElement('input'); code.type = 'hidden'; code.className = 'mapping-code';
  const button = actionButton(); button.classList.add('mapping-quantity-select');
  button.setAttribute('role', 'combobox'); button.setAttribute('aria-haspopup', 'listbox');
  button.setAttribute('aria-expanded', 'false'); button.setAttribute('aria-label', 'Grandeur de la correspondance');
  const list = document.createElement('ul');
  list.id = 'mapping-quantity-options-' + (++mappingPickerSequence);
  list.className = 'mapping-quantity-options'; list.setAttribute('role', 'listbox'); list.hidden = true;
  button.setAttribute('aria-controls', list.id);
  const quantities = [...state.quantities];
  if (initialCode && !quantities.some(q => q.code === initialCode))
    quantities.push({code: initialCode, label: initialCode, icon: 'other'});
  const display = document.createElement('span'); display.className = 'mapping-quantity-display';
  const arrow = document.createElement('span'); arrow.className = 'picker-arrow'; arrow.textContent = '▾';
  arrow.setAttribute('aria-hidden', 'true'); button.append(display, arrow);
  let current = -1;
  const close = () => {
    list.hidden = true; button.setAttribute('aria-expanded', 'false');
    button.removeAttribute('aria-activedescendant'); current = -1;
    if (activeMappingPicker?.element === element) activeMappingPicker = null;
  };
  const activate = index => {
    if (!quantities.length) return;
    current = Math.max(0, Math.min(index, quantities.length - 1));
    [...list.children].forEach((option, i) => option.classList.toggle('is-active', i === current));
    button.setAttribute('aria-activedescendant', list.children[current].id);
    list.children[current].scrollIntoView({block: 'nearest'});
  };
  const choose = index => {
    const q = quantities[index];
    if (!q) return;
    code.value = q.code;
    const label = (q.label || q.code) + ' (' + q.code + ')';
    display.replaceChildren(iconImage(q.icon || 'other'), document.createTextNode(label));
    button.setAttribute('aria-label', 'Grandeur de la correspondance : ' + label);
    [...list.children].forEach((option, i) => option.setAttribute('aria-selected', String(i === index)));
    close();
  };
  const open = () => {
    if (activeMappingPicker && activeMappingPicker.element !== element) activeMappingPicker.close();
    activeMappingPicker = {element, close};
    list.hidden = false; button.setAttribute('aria-expanded', 'true');
    const bounds = button.getBoundingClientRect(), dialog = button.closest('dialog').getBoundingClientRect();
    element.classList.toggle('opens-up', dialog.bottom - bounds.bottom < 190 && bounds.top - dialog.top > 190);
    activate(Math.max(0, quantities.findIndex(q => q.code === code.value)));
  };
  quantities.forEach((q, index) => {
    const option = document.createElement('li'); option.id = list.id + '-' + index;
    option.setAttribute('role', 'option'); option.setAttribute('aria-selected', 'false');
    option.append(iconImage(q.icon || 'other'), document.createTextNode((q.label || q.code) + ' (' + q.code + ')'));
    option.onpointerdown = event => event.preventDefault();
    option.onclick = () => { choose(index); button.focus(); };
    list.append(option);
  });
  button.onclick = () => { if (list.hidden) open(); else close(); };
  button.onkeydown = event => {
    if (event.key === 'Escape' && !list.hidden) { event.preventDefault(); event.stopPropagation(); close(); return; }
    if (event.key === 'Tab') { close(); return; }
    if (!['ArrowDown', 'ArrowUp', 'Home', 'End', 'Enter', ' '].includes(event.key)) return;
    event.preventDefault();
    if (list.hidden) { open(); return; }
    if (event.key === 'Enter' || event.key === ' ') choose(current);
    else if (event.key === 'Home') activate(0);
    else if (event.key === 'End') activate(quantities.length - 1);
    else activate(current + (event.key === 'ArrowDown' ? 1 : -1));
  };
  const initial = quantities.findIndex(q => q.code === initialCode);
  if (initial >= 0) choose(initial);
  else display.textContent = 'Choisir une grandeur';
  element.append(code, button, list);
  return element;
}
// Edit and validate the JSON mappings belonging to a shared profile.
function createMappingEditor(rows, addButton, empty, placeholder) {
  const updateEmpty = () => { if (empty) empty.hidden = !!rows.children.length; };
  function add(path = '', code = '') {
    const row = document.createElement('tr'); row.className = 'mapping';
    const input = document.createElement('input'); input.className = 'mapping-path';
    input.placeholder = placeholder; input.value = path; input.required = true;
    input.setAttribute('aria-label', 'Chemin JSON');
    const picker = quantityPicker(code), remove = actionButton('danger');
    remove.classList.add('mapping-remove'); remove.textContent = 'Retirer';
    remove.onclick = () => {
      if (activeMappingPicker && row.contains(activeMappingPicker.element)) activeMappingPicker.close();
      const next = row.nextElementSibling || row.previousElementSibling;
      row.remove(); updateEmpty();
      (next?.querySelector('.mapping-path') || addButton).focus();
    };
    for (const [label, control] of [['Chemin JSON', input], ['Grandeur', picker], ['Action', remove]]) {
      const cell = document.createElement('td'); cell.dataset.label = label; cell.append(control); row.append(cell);
    }
    rows.append(row); updateEmpty();
    return row;
  }
  function set(values) {
    if (activeMappingPicker && rows.contains(activeMappingPicker.element)) activeMappingPicker.close();
    rows.replaceChildren();
    for (const value of values) add(value.path, value.code);
    updateEmpty();
  }
  function read() {
    return [...rows.querySelectorAll('.mapping')].map(row => {
      const path = row.querySelector('.mapping-path').value.trim();
      const code = row.querySelector('.mapping-code').value;
      if (!path || !code) throw new Error('Renseignez le chemin JSON et la grandeur de chaque correspondance.');
      return {path, code};
    });
  }
  return {add, set, read};
}
const profileMappings = createMappingEditor($('#mapping-rows'), $('#add-mapping'), $('#mapping-empty'), '/TempC_SHT');
let editingProfileId = '';
function renderProfiles() {
  const body = $('#profile-rows'); body.replaceChildren();
  for (const p of state.profiles) {
    const row = document.createElement('tr'); row.classList.toggle('editing-profile', p.id === editingProfileId);
    const name = document.createElement('th'); name.scope = 'row'; name.textContent = p.name; row.append(name);
    for (const [index, value] of [p.id, p.description || '—', p.mappings.length].entries()) {
      const cell = document.createElement('td'); cell.textContent = value;
      if (index === 1) { cell.className = 'profile-description'; cell.title = p.description || ''; }
      row.append(cell);
    }
    const cell = document.createElement('td'), edit = actionButton();
    edit.textContent = 'Modifier'; edit.dataset.profileId = p.id;
    edit.setAttribute('aria-pressed', String(p.id === editingProfileId)); edit.onclick = () => editProfile(p);
    cell.append(edit); row.append(cell); body.append(row);
  }
  if (!state.profiles.length) {
    const row = document.createElement('tr'), cell = document.createElement('td');
    cell.colSpan = 5; cell.textContent = 'Aucun profil enregistré.'; row.append(cell); body.append(row);
  }
}
function editProfile(p) {
  editingProfileId = p?.id || '';
  const f = fields($('#profile-form'));
  f.id.value = p?.id || ''; f.id.readOnly = !!p;
  f.name.value = p?.name || '';
  f.description.value = p?.description || '';
  profileMappings.set(p?.mappings || [{path: '', code: ''}]);
  $('#profile-form-title').textContent = p ? 'Modifier le profil' : 'Créer un profil';
  $('#save-profile').textContent = p ? 'Enregistrer le profil' : 'Créer le profil';
  notice(''); renderProfiles(); $('#profile-dialog').showModal();
  (p ? f.name : f.id).focus({preventScroll: true});
}
$('#profile-dialog').addEventListener('close', () => {
  if (activeMappingPicker) activeMappingPicker.close();
  const previous = editingProfileId; editingProfileId = ''; renderProfiles();
  $('#profile-dialog .dialog-notice').hidden = true;
  const button = [...$('#profile-rows').querySelectorAll('button')].find(b => b.dataset.profileId === previous);
  (button || $('#new-profile')).focus();
});
async function reloadProfiles() {
  state.profiles = await api('profiles');
  renderProfiles();
  const select = fields($('#device-form')).profile;
  const previous = select.value;
  select.replaceChildren(...state.profiles.map(p => {
    const opt = document.createElement('option'); opt.value = p.id; opt.textContent = p.name; return opt;
  }));
  if (state.profiles.some(p => p.id === previous)) select.value = previous;
  renderDevices();
}
$('#add-mapping').onclick = () => profileMappings.add().querySelector('.mapping-path').focus();
$('#profile-form').onsubmit = action(async () => {
  const f = fields($('#profile-form'));
  const p = {id: f.id.value.trim(), name: f.name.value.trim(), description: f.description.value.trim(), mappings: profileMappings.read()};
  if (!editingProfileId && state.profiles.some(profile => profile.id === p.id))
    throw new Error('Cet identifiant de profil existe déjà.');
  await api('profiles', 'PUT', p); await reloadProfiles(); $('#profile-dialog').close(); notice('Profil enregistré.');
});

$('#new-profile').onclick = () => editProfile(null);
$('#cancel-profile').onclick = () => $('#profile-dialog').close();
