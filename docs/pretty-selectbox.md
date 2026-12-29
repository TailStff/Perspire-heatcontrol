# PrettySelectbox

`PrettySelectbox` enhances a single native `<select>`. Load
`/pretty-selectbox.css` and `/pretty-selectbox.js` before the code that creates
the component. The native select retains its name, value and form submission
behavior.

```js
const picker = new PrettySelectbox(document.querySelector('#my-select'), {
  placement: 'auto',
  labelledBy: 'my-label',
  renderOption: option => option.label
});

picker.select.addEventListener('change', () => console.log(picker.select.value));
picker.setValue('example', {emit: true});
```

`placement` accepts `auto` (default), `top` or `bottom`. The list stays within
the available space of the viewport and clipping ancestors, including dialogs.
`maxHeight` defaults to 240 pixels. `renderOption` may return text or a new DOM
node, including a fragment with an icon and label. `labelledBy` accepts the ID
of a visible label.

Call `refresh()` after changing the native options or disabled state. Call
`sync()` after assigning the native value directly, or use `setValue()`.
`setValue` emits `input` and `change` only when `emit` is true and the value
changes. `close()` closes the list, and `destroy()` restores the native select
and removes the component listeners.

Default styles live in `web/pretty-selectbox.css`. Override the `--pretty-select-*`
properties on `.pretty-selectbox` or a containing element to customize them.
