'use strict';

/** Enhance a single native select with an icon-capable, keyboard-accessible list. */
class PrettySelectbox {
  static sequence = 0;

  /**
   * placement is auto, top or bottom. renderOption may return a Node or text.
   * The native select remains the source of form values and change events.
   */
  constructor(select, {placement = 'auto', renderOption = option => option.label,
    labelledBy = '', placeholder = 'Sélectionner', maxHeight = 240} = {}) {
    if (!(select instanceof HTMLSelectElement) || select.multiple)
      throw new TypeError('PrettySelectbox requires a single select.');
    if (!['auto', 'top', 'bottom'].includes(placement)) throw new RangeError('Invalid placement.');
    this.select = select;
    this.placement = placement;
    this.renderOption = renderOption;
    this.placeholder = placeholder;
    this.maxHeight = maxHeight;
    this.active = -1;
    this.options = [];
    this.listeners = new AbortController();
    this.originalTabIndex = select.getAttribute('tabindex');
    this.originalAriaHidden = select.getAttribute('aria-hidden');
    const id = 'pretty-selectbox-' + (++PrettySelectbox.sequence);
    this.element = document.createElement('div');
    this.element.className = 'pretty-selectbox';
    this.button = document.createElement('button');
    this.button.type = 'button'; this.button.className = 'pretty-selectbox-trigger';
    this.button.setAttribute('role', 'combobox');
    this.button.setAttribute('aria-haspopup', 'listbox');
    this.button.setAttribute('aria-expanded', 'false');
    this.button.setAttribute('aria-controls', id + '-list');
    this.content = document.createElement('span');
    this.content.className = 'pretty-selectbox-content'; this.content.id = id + '-value';
    const arrow = document.createElement('span');
    arrow.className = 'pretty-selectbox-arrow'; arrow.textContent = '▾';
    arrow.setAttribute('aria-hidden', 'true');
    this.button.append(this.content, arrow);
    this.list = document.createElement('div');
    this.list.id = id + '-list'; this.list.className = 'pretty-selectbox-list';
    this.list.setAttribute('role', 'listbox'); this.list.hidden = true;
    this.error = document.createElement('span');
    this.error.id = id + '-error'; this.error.className = 'pretty-selectbox-error';
    this.error.setAttribute('role', 'alert'); this.error.hidden = true;
    this.button.setAttribute('aria-describedby', this.error.id);
    if (labelledBy) {
      this.button.setAttribute('aria-labelledby', labelledBy + ' ' + this.content.id);
      this.list.setAttribute('aria-labelledby', labelledBy);
    } else {
      const label = select.labels?.[0]?.textContent.trim() || select.getAttribute('aria-label') || 'Sélection';
      this.button.setAttribute('aria-label', label);
      this.list.setAttribute('aria-label', label);
    }
    select.before(this.element);
    this.element.append(select, this.button, this.list);
    this.element.after(this.error);
    select.classList.add('pretty-selectbox-native');
    select.tabIndex = -1; select.setAttribute('aria-hidden', 'true');
    const on = (target, type, fn, options = {}) =>
      target.addEventListener(type, fn, {...options, signal: this.listeners.signal});
    on(this.button, 'click', () => this.list.hidden ? this.open() : this.close());
    on(this.button, 'keydown', event => this.keydown(event));
    on(this.button, 'blur', () => this.close());
    on(document, 'pointerdown', event => { if (!this.element.contains(event.target)) this.close(); });
    on(select, 'change', () => this.sync());
    on(select, 'focus', () => this.button.focus());
    on(select, 'invalid', event => {
      // The visible trigger receives focus when native form validation fails.
      event.preventDefault();
      this.button.setAttribute('aria-invalid', 'true');
      this.error.textContent = select.validationMessage;
      this.error.hidden = false;
      this.button.focus();
    });
    if (select.form) on(select.form, 'reset', () => setTimeout(() => this.sync(), 0));
    on(window, 'resize', () => this.close());
    this.refresh();
  }

  /** Rebuild after changing the native select's options or disabled state. */
  refresh() {
    this.close();
    this.options = [...this.select.options];
    this.list.replaceChildren();
    this.options.forEach((option, index) => {
      const item = document.createElement('div');
      item.id = this.list.id + '-' + index;
      item.className = 'pretty-selectbox-option';
      item.setAttribute('role', 'option');
      item.setAttribute('aria-disabled', String(this.isDisabled(index)));
      item.append(this.renderContent(option));
      item.onpointerdown = event => event.preventDefault();
      item.onclick = () => { if (!this.isDisabled(index)) this.choose(index); };
      this.list.append(item);
    });
    this.sync();
  }

  renderContent(option) {
    const content = this.renderOption(option);
    return content instanceof Node ? content : document.createTextNode(String(content ?? ''));
  }

  isDisabled(index) {
    const option = this.options[index];
    return !option || option.disabled || (option.parentElement?.tagName === 'OPTGROUP' && option.parentElement.disabled);
  }

  /** Synchronize the display after changing select.value programmatically. */
  sync() {
    const option = this.select.options[this.select.selectedIndex];
    this.content.replaceChildren(option ? this.renderContent(option) : document.createTextNode(this.placeholder));
    this.button.disabled = this.select.disabled;
    this.button.setAttribute('aria-required', String(this.select.required));
    if (this.select.validity.valid) {
      this.button.removeAttribute('aria-invalid'); this.error.hidden = true; this.error.textContent = '';
    }
    [...this.list.children].forEach((item, index) =>
      item.setAttribute('aria-selected', String(index === this.select.selectedIndex)));
  }

  /** Set a value, optionally emitting native input and change events. */
  setValue(value, {emit = false} = {}) {
    const previous = this.select.value;
    this.select.value = value;
    this.sync();
    if (emit && this.select.value !== previous) {
      this.select.dispatchEvent(new Event('input', {bubbles: true}));
      this.select.dispatchEvent(new Event('change', {bubbles: true}));
    }
  }

  open() {
    if (this.button.disabled || !this.options.length || !this.list.hidden) return;
    // Keep the list inside the viewport and any clipping ancestor, including dialogs.
    const anchor = this.button.getBoundingClientRect();
    let top = 0, bottom = window.innerHeight;
    for (let parent = this.element.parentElement; parent && parent !== document.body; parent = parent.parentElement) {
      const style = getComputedStyle(parent);
      if (/(auto|scroll|hidden|clip)/.test(style.overflowY)) {
        const rect = parent.getBoundingClientRect();
        top = Math.max(top, rect.top + parent.clientTop);
        bottom = Math.min(bottom, rect.top + parent.clientTop + parent.clientHeight);
      }
    }
    const above = Math.max(0, anchor.top - top - 4), below = Math.max(0, bottom - anchor.bottom - 4);
    const upwards = this.placement === 'top' || (this.placement === 'auto' && below < this.maxHeight && above > below);
    this.element.classList.toggle('opens-up', upwards);
    this.list.style.maxHeight = Math.min(this.maxHeight, upwards ? above : below) + 'px';
    this.list.hidden = false;
    this.button.setAttribute('aria-expanded', 'true');
    const selected = this.select.selectedIndex;
    this.activate(selected >= 0 && !this.isDisabled(selected) ? selected : this.nextEnabled(-1, 1));
  }

  close() {
    this.list.hidden = true;
    this.button.setAttribute('aria-expanded', 'false');
    this.button.removeAttribute('aria-activedescendant');
    this.active = -1;
  }

  nextEnabled(index, step) {
    for (let i = index + step; i >= 0 && i < this.options.length; i += step)
      if (!this.isDisabled(i)) return i;
    return -1;
  }

  activate(index) {
    if (index < 0 || this.isDisabled(index)) return;
    this.active = index;
    [...this.list.children].forEach((item, i) => item.classList.toggle('is-active', i === index));
    const item = this.list.children[index];
    this.button.setAttribute('aria-activedescendant', item.id);
    // Scroll the list only, so the surrounding form stays in place.
    const itemRect = item.getBoundingClientRect(), listRect = this.list.getBoundingClientRect();
    if (itemRect.top < listRect.top) this.list.scrollTop -= listRect.top - itemRect.top;
    else if (itemRect.bottom > listRect.bottom) this.list.scrollTop += itemRect.bottom - listRect.bottom;
  }

  choose(index) {
    if (this.isDisabled(index)) return;
    this.setValue(this.options[index].value, {emit: true});
    this.close(); this.button.focus({preventScroll: true});
  }

  keydown(event) {
    const open = !this.list.hidden;
    if (event.key === 'Tab') { this.close(); return; }
    if (event.key === 'Escape' && open) { event.preventDefault(); this.close(); return; }
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      if (open) this.choose(this.active); else this.open();
      return;
    }
    if (['ArrowDown', 'ArrowUp', 'Home', 'End'].includes(event.key)) {
      event.preventDefault();
      if (!open) this.open();
      if (!open && event.key.startsWith('Arrow')) return;
      const index = event.key === 'Home' ? this.nextEnabled(-1, 1) :
        event.key === 'End' ? this.nextEnabled(this.options.length, -1) :
        this.nextEnabled(this.active, event.key === 'ArrowDown' ? 1 : -1);
      if (index >= 0) this.activate(index);
      return;
    }
    if (event.key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
      const normalize = value => value.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
      const index = this.options.findIndex((option, i) => !this.isDisabled(i) && normalize(option.label).startsWith(normalize(event.key)));
      if (index >= 0) { event.preventDefault(); if (!open) this.open(); this.activate(index); }
    }
  }

  /** Restore the original native control and remove all component listeners. */
  destroy() {
    this.listeners.abort();
    this.select.classList.remove('pretty-selectbox-native');
    for (const [name, value] of [['tabindex', this.originalTabIndex], ['aria-hidden', this.originalAriaHidden]])
      if (value === null) this.select.removeAttribute(name); else this.select.setAttribute(name, value);
    this.element.before(this.select); this.element.remove(); this.error.remove();
  }
}
