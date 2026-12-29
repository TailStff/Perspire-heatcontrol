'use strict';

function quantityPicker(initialCode = '') {
  const element = document.createElement('div'); element.className = 'mapping-quantity-picker';
  const select = document.createElement('select'); select.className = 'mapping-code';
  select.setAttribute('aria-label', 'Grandeur de la correspondance');
  const placeholder = new Option('Choisir une grandeur', ''); placeholder.disabled = true;
  select.add(placeholder);
  const quantities = [...state.quantities];
  if (initialCode && !quantities.some(q => q.code === initialCode))
    quantities.push({code: initialCode, label: initialCode, icon: 'other'});
  for (const quantity of quantities) {
    const option = new Option((quantity.label || quantity.code) + ' (' + quantity.code + ')', quantity.code);
    option.dataset.icon = quantity.icon || 'other'; select.add(option);
  }
  select.value = initialCode || ''; element.append(select);
  element.selectbox = new PrettySelectbox(select, {
    placement: 'auto',
    renderOption: option => {
      if (!option.value) return option.label;
      const content = document.createDocumentFragment();
      content.append(iconImage(option.dataset.icon || 'other'), document.createTextNode(option.label));
      return content;
    }
  });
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
      picker.selectbox.destroy();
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
    for (const picker of rows.querySelectorAll('.mapping-quantity-picker')) picker.selectbox.destroy();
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
  for (const picker of $('#mapping-rows').querySelectorAll('.mapping-quantity-picker')) picker.selectbox.close();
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
