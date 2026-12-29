'use strict';

let editingUsername = '';
function editUser(user) {
  editingUsername = user?.username || '';
  const f = fields($('#user-form'));
  f.username.value = user?.username || ''; f.username.readOnly = !!user;
  f.role.value = user?.role || 'user'; f.enabled.checked = user?.enabled ?? true;
  f.password.value = ''; f.password.required = !user;
  const self = user?.username === state.session.username;
  f.role.disabled = self; f.enabled.disabled = self;
  $('#user-self-note').hidden = !self;
  $('#user-form-title').textContent = user ? 'Modifier le compte' : 'Créer un compte';
  $('#save-user').textContent = user ? 'Enregistrer le compte' : 'Créer le compte';
  notice(''); renderUsers(); $('#user-dialog').showModal();
  (user ? f.password : f.username).focus({preventScroll: true});
}
function renderUsers() {
  const body = $('#user-rows'); body.replaceChildren();
  for (const user of state.users) {
    const row = document.createElement('tr');
    row.classList.toggle('editing-user', user.username === editingUsername);
    for (const value of [user.username, user.role === 'admin' ? 'Administrateur' : 'Utilisateur', user.enabled ? 'Actif' : 'Désactivé']) {
      const cell = document.createElement('td'); cell.textContent = value; row.append(cell);
    }
    const actions = document.createElement('td'), edit = actionButton();
    edit.dataset.username = user.username; edit.setAttribute('aria-pressed', String(user.username === editingUsername));
    edit.type = 'button'; edit.textContent = 'Modifier'; edit.onclick = () => editUser(user); actions.append(edit);
    if (user.username !== state.session.username) {
      const remove = actionButton('danger'); remove.textContent = 'Supprimer';
      remove.onclick = action(async () => {
        if (!confirm('Supprimer le compte ' + user.username + ' ?')) return;
        await api('users/delete', 'POST', {username: user.username});
        await reloadUsers(); notice('Compte supprimé.');
      });
      actions.append(remove);
    }
    row.append(actions); body.append(row);
  }
}
async function reloadUsers() {
  state.users = await api('users'); renderUsers();
}
$('#user-dialog').addEventListener('close', () => {
  const previous = editingUsername; editingUsername = ''; renderUsers();
  $('#user-dialog .dialog-notice').hidden = true; fields($('#user-form')).password.value = '';
  const button = [...$('#user-rows').querySelectorAll('button[data-username]')].find(b => b.dataset.username === previous);
  (button || $('#new-user')).focus();
});
$('#new-user').onclick = () => editUser(null);
$('#cancel-user').onclick = () => $('#user-dialog').close();
$('#user-form').onsubmit = action(async () => {
  const f = fields($('#user-form'));
  const user = {username: f.username.value.trim(), role: f.role.value, enabled: f.enabled.checked,
    password: f.password.value, create: !f.username.readOnly};
  if (user.create && state.users.some(existing => existing.username === user.username))
    throw new Error('Cet identifiant existe déjà.');
  await api('users', 'PUT', user);
  if (user.username === state.session.username) { location.reload(); return; }
  await reloadUsers(); $('#user-dialog').close(); notice('Compte enregistré.');
});
