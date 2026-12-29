'use strict';

/**
 * Select a time window inside the global period for one quantity view.
 * The host owns the reference period, fetching and live refresh.
 */
const HeatChartNavigation = (() => {
  const steps = 1000000;
  const clamp = (value, min, max) => Math.max(min, Math.min(max, value));

  function limits(view) {
    const min = view.domainFrom, max = view.domainTo;
    return {min, max, span: max - min, minSteps: Math.min(steps, Math.max(1, Math.ceil(1000 * steps / (max - min))))};
  }
  function position(time, range) {
    return Math.round(clamp((time - range.min) / range.span, 0, 1) * steps);
  }
  function timeAt(step, range) {
    return Math.round(range.min + clamp(step, 0, steps) / steps * range.span);
  }
  function create(view, title, onMove) {
    const nav = document.createElement('div');
    nav.className = 'chart-navigation';
    nav.setAttribute('role', 'group');
    nav.setAttribute('aria-label', 'Fenêtre temporelle : ' + title);
    const heading = document.createElement('strong');
    heading.textContent = 'Fenêtre temporelle · ' + title;
    const selected = document.createElement('span');
    selected.className = 'chart-navigation-date';
    const reference = document.createElement('span');
    reference.className = 'chart-navigation-reference';
    const track = document.createElement('div');
    track.className = 'chart-navigation-track';
    const rail = document.createElement('div');
    rail.className = 'chart-navigation-rail';
    const overview = document.createElement('div');
    overview.className = 'chart-navigation-overview';
    const windowBar = document.createElement('div');
    windowBar.className = 'chart-navigation-window';
    windowBar.title = 'Déplacer la fenêtre sélectionnée';
    rail.append(overview, windowBar);
    function handle(label) {
      const input = document.createElement('input');
      input.type = 'range'; input.min = '0'; input.max = String(steps); input.step = '1';
      input.setAttribute('aria-label', label + ' : ' + title);
      return input;
    }
    const start = handle('Début de la fenêtre'), end = handle('Fin de la fenêtre');
    track.append(rail, start, end);
    const reset = document.createElement('button');
    reset.type = 'button'; reset.className = 'btn chart-navigation-button';
    reset.textContent = 'Toute la période';
    let draft = null, pan = null, overviewData = null;
    function paint(a, b) {
      const r = limits(view);
      start.value = String(a); end.value = String(b);
      windowBar.style.left = (a / steps * 100) + '%';
      windowBar.style.width = ((b - a) / steps * 100) + '%';
      const from = timeAt(a, r), to = timeAt(b, r);
      selected.textContent = HeatLocale.full(from) + ' → ' + HeatLocale.full(to);
      start.setAttribute('aria-valuetext', HeatLocale.full(from));
      end.setAttribute('aria-valuetext', HeatLocale.full(to));
    }
    function sync() {
      if (draft) return;
      const r = limits(view);
      reference.textContent = 'Période de référence · ' + HeatLocale.full(r.min) + ' → ' + HeatLocale.full(r.max);
      paint(position(view.from, r), position(view.to, r));
      reset.disabled = view.from === r.min && view.to === r.max;
    }
    function preview(a, b) {
      draft = {a, b};
      view.interacting = true;
      paint(a, b);
    }
    function commit() {
      if (!draft) return;
      const {a, b} = draft, r = limits(view);
      draft = null; view.interacting = false;
      const from = timeAt(a, r), to = timeAt(b, r);
      if (from < to && (from !== view.from || to !== view.to)) onMove(from, to, a === 0 && b === steps);
      else sync();
    }
    function cancel() {
      draft = null; pan = null; view.interacting = false; sync();
    }
    function changeHandle(which) {
      const r = limits(view);
      let a = Number(start.value), b = Number(end.value);
      if (which === 'start') a = clamp(a, 0, b - r.minSteps);
      else b = clamp(b, a + r.minSteps, steps);
      preview(a, b);
    }
    start.addEventListener('input', () => changeHandle('start'));
    end.addEventListener('input', () => changeHandle('end'));
    for (const input of [start, end]) {
      input.addEventListener('change', commit);
      input.addEventListener('pointercancel', cancel);
      input.addEventListener('blur', () => { if (draft && !pan) cancel(); });
    }
    function pointerStep(event) {
      const rect = rail.getBoundingClientRect();
      return Math.round(clamp((event.clientX - rect.left) / rect.width, 0, 1) * steps);
    }
    // Drag the selected region to pan while preserving its duration.
    windowBar.addEventListener('pointerdown', event => {
      if (event.button !== 0) return;
      event.preventDefault();
      pan = {pointer: event.pointerId, origin: pointerStep(event), a: Number(start.value), b: Number(end.value)};
      windowBar.setPointerCapture(event.pointerId);
      preview(pan.a, pan.b);
    });
    windowBar.addEventListener('pointermove', event => {
      if (!pan || event.pointerId !== pan.pointer) return;
      const delta = clamp(pointerStep(event) - pan.origin, -pan.a, steps - pan.b);
      preview(pan.a + delta, pan.b + delta);
    });
    windowBar.addEventListener('pointerup', event => {
      if (!pan || event.pointerId !== pan.pointer) return;
      const unchanged = draft && draft.a === pan.a && draft.b === pan.b;
      pan = null;
      if (unchanged) cancel(); else commit();
    });
    windowBar.addEventListener('pointercancel', cancel);
    function resetWindow() {
      cancel();
      onMove(view.domainFrom, view.domainTo, true);
    }
    windowBar.addEventListener('dblclick', event => {
      event.preventDefault();
      resetWindow();
    });
    reset.onclick = resetWindow;
    windowBar.title = 'Glisser pour déplacer · Double-cliquer pour afficher toute la période';
    nav.append(heading, selected, track, reference, reset);
    nav.sync = sync;
    nav.setOverview = (data, draw) => {
      if (data && data !== overviewData) {
        overviewData = data;
        overview.replaceChildren(draw(data));
      }
    };
    sync();
    return nav;
  }
  return {create, limits, position, timeAt, steps};
})();

if (typeof module !== 'undefined' && module.exports) module.exports = HeatChartNavigation;
