'use strict';
// Optional Chromium interaction test. Set CHROME_BIN to the browser executable.
const test = require('node:test');
const assert = require('node:assert/strict');
const {spawn} = require('node:child_process');
const {mkdtemp, rm, readFile} = require('node:fs/promises');
const {tmpdir} = require('node:os');
const path = require('node:path');
const http = require('node:http');
const pause = ms => new Promise(resolve => setTimeout(resolve, ms));

test('drag handles and restore dashboard charts after tab changes in Chromium', {skip: !process.env.CHROME_BIN}, async () => {
  const files = Object.fromEntries(await Promise.all(['chart-navigation.js', 'chart-controller.js', 'chart-view.js', 'style.css', 'index.html',
    'locale.js', 'charts.js', 'chart-adapter.js', 'core.js', 'ui-components.js', 'pretty-selectbox.js', 'pretty-selectbox.css', 'devices-common.js',
    'profiles.js', 'quantities.js', 'lorawan-devices.js', 'zigbee-devices.js', 'lorawan-mqtt.js',
    'zigbee-mqtt.js', 'users.js', 'usb-export.js', 'backups.js', 'app.js'].map(async name =>
    [name, await readFile(path.join(__dirname, '../web', name))])));
  files['dashboard-api-mock.js'] = await readFile(path.join(__dirname, 'dashboard-api-mock.js'));
  const server = http.createServer((req, res) => {
    const name = req.url.slice(1);
    if (name === 'dashboard-test') {
      res.setHeader('Content-Type', 'text/html');
      res.end(String(files['index.html']).replace('<head>', '<head><script src="/dashboard-api-mock.js"></script>'));
      return;
    }
    if (files[name]) {
      res.setHeader('Content-Type', name.endsWith('.css') ? 'text/css' : 'application/javascript');
      res.end(files[name]); return;
    }
    res.setHeader('Content-Type', 'text/html');
    res.end(`<!doctype html><link rel="stylesheet" href="/style.css">
      <script>const HeatLocale = {full: String};</script>
      <script src="/chart-navigation.js"></script><main id="root"></main>
      <script>
        const view = {from: 0, to: 10000000, domainFrom: 0, domainTo: 10000000};
        const moves = [];
        const nav = HeatChartNavigation.create(view, 'Test', (from, to, full) => {
          moves.push([from, to, full]); Object.assign(view, {from, to}); nav.sync();
        });
        document.querySelector('#root').append(nav);
      </script>`);
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const profile = await mkdtemp(path.join(tmpdir(), 'hc-chrome-'));
  const browser = spawn(process.env.CHROME_BIN, ['--headless', '--disable-gpu',
    '--remote-debugging-port=0', '--user-data-dir=' + profile, 'about:blank'], {windowsHide: true});
  let socket;
  try {
    const endpoint = await new Promise((resolve, reject) => {
      const timeout = setTimeout(() => reject(new Error('Chromium startup timed out')), 15000);
      browser.once('error', error => { clearTimeout(timeout); reject(error); });
      // Windows Chromium may write the endpoint to DevToolsActivePort instead of stderr.
      const pollEndpoint = async () => {
        for (let i = 0; i < 140; i++) {
          try {
            const [port, endpoint] = (await readFile(path.join(profile, 'DevToolsActivePort'), 'utf8')).trim().split(/\r?\n/);
            if (port && endpoint) { clearTimeout(timeout); resolve('ws://127.0.0.1:' + port + endpoint); return; }
          } catch { /* The browser has not created the file yet. */ }
          await pause(100);
        }
      };
      void pollEndpoint();
      browser.stderr.on('data', chunk => {
        const match = /DevTools listening on (ws:\/\/[^\s]+)/.exec(String(chunk));
        if (match) { clearTimeout(timeout); resolve(match[1]); }
      });
    });
    const origin = 'http://' + new URL(endpoint).host;
    const pages = await (await fetch(origin + '/json/list')).json();
    socket = new WebSocket(pages.find(p => p.type === 'page').webSocketDebuggerUrl);
    await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
    let id = 0;
    const pending = new Map();
    socket.onmessage = event => {
      const message = JSON.parse(event.data), task = pending.get(message.id);
      if (task) { pending.delete(message.id); message.error ? task.reject(message.error) : task.resolve(message.result); }
    };
    const call = (method, params = {}) => new Promise((resolve, reject) => {
      const next = ++id; pending.set(next, {resolve, reject});
      socket.send(JSON.stringify({id: next, method, params}));
    });
    const evaluate = async expression => (await call('Runtime.evaluate', {expression, returnByValue: true})).result.value;
    await call('Page.navigate', {url: 'http://127.0.0.1:' + server.address().port});
    for (let i = 0; i < 100 && !await evaluate("!!document.querySelector('.chart-navigation-track')"); i++) await pause(100);
    const rect = await evaluate("JSON.stringify(document.querySelector('.chart-navigation-track').getBoundingClientRect())");
    const {left, top, width, height} = JSON.parse(rect);
    const mouse = (type, x, button = 'none') => call('Input.dispatchMouseEvent', {
      type, x, y: top + height / 2, button, clickCount: 1
    });
    async function drag(from, to) {
      await mouse('mouseMoved', from);
      await mouse('mousePressed', from, 'left');
      await mouse('mouseMoved', to, 'left');
      await mouse('mouseReleased', to, 'left');
    }
    await drag(left + 8, left + width * .25);
    let values = await evaluate('([view.from, view.to, moves.length])');
    assert.ok(values[0] > 2000000 && values[0] < 3000000, String(values));
    assert.equal(values[1], 10000000);
    await drag(left + width - 8, left + width * .75);
    values = await evaluate('([view.from, view.to, moves.length])');
    assert.ok(values[1] > 7000000 && values[1] < 8000000, String(values));
    const duration = values[1] - values[0];
    await drag(left + width * .5, left + width * .6);
    values = await evaluate('([view.from, view.to, moves.length])');
    assert.ok(values[0] > 3000000, String(values));
    assert.ok(Math.abs(values[1] - values[0] - duration) < 3, String(values));
    assert.equal(values[2], 3);
    const clickX = left + width * .6, clickY = top + height / 2;
    for (const clickCount of [1, 2]) {
      await call('Input.dispatchMouseEvent', {type: 'mousePressed', x: clickX, y: clickY, button: 'left', clickCount});
      await call('Input.dispatchMouseEvent', {type: 'mouseReleased', x: clickX, y: clickY, button: 'left', clickCount});
    }
    values = await evaluate('([view.from, view.to, moves.length, moves.at(-1)[2]])');
    assert.deepEqual(values, [0, 10000000, 4, true]);

    await call('Page.navigate', {url: 'http://127.0.0.1:' + server.address().port + '/dashboard-test'});
    const waitFor = async expression => {
      for (let i = 0; i < 100; i++) {
        if (await evaluate(expression)) return;
        await pause(100);
      }
      assert.fail('Timed out: ' + expression);
    };
    const chartVisible = "!!document.querySelector('#history .chart-view svg') && " +
      "document.querySelector('#history .chart-view').getClientRects().length > 0";
    await waitFor(chartVisible);
    // Shared selection styles and responsive rules should agree across controls.
    assert.equal(await evaluate(`(() => {
      const filter = document.createElement('div'), label = document.createElement('label');
      const checkbox = document.createElement('input'); checkbox.type = 'checkbox'; checkbox.checked = true;
      filter.className = 'filter-options'; label.append(checkbox); filter.append(label);
      const usb = document.createElement('div'); usb.className = 'usb-device selected';
      document.body.append(filter, usb);
      const same = getComputedStyle(label).backgroundColor === getComputedStyle(usb).backgroundColor &&
        getComputedStyle(label).borderColor === getComputedStyle(usb).borderColor;
      filter.remove(); usb.remove(); return same;
    })()`), true);
    await call('Emulation.setDeviceMetricsOverride', {width: 500, height: 900, deviceScaleFactor: 1, mobile: false});
    assert.deepEqual(await evaluate(`([getComputedStyle(document.querySelector('header')).flexDirection,
      getComputedStyle(document.querySelector('#main-nav')).gridTemplateColumns.split(' ').length,
      getComputedStyle(document.querySelector('.chart-view')).borderRadius])`), ['column', 2, '4px']);
    await call('Emulation.clearDeviceMetricsOverride');
    // Navigating one quantity must preserve the other chart's DOM and listeners.
    await waitFor("!!document.querySelector('[data-chart-view=HR] .chart-card')");
    await evaluate(`(() => {
      window.previousTemperature = document.querySelector('[data-chart-view=TMP] .chart-card');
      window.previousHumidity = document.querySelector('[data-chart-view=HR] .chart-card');
      const view = state.chartViews.get('TMP');
      window.navigationDone = false;
      void navigateChart('TMP', view.from + 60000, view.to - 60000, false)
        .then(() => { window.navigationDone = true; });
    })()`);
    await waitFor('window.navigationDone');
    assert.equal(await evaluate("document.querySelector('[data-chart-view=HR] .chart-card') === window.previousHumidity"), true);
    assert.equal(await evaluate("document.querySelector('[data-chart-view=TMP] .chart-card') !== window.previousTemperature"), true);
    // A global mode change still redraws both quantity views.
    await evaluate("window.previousTemperature = document.querySelector('[data-chart-view=TMP] .chart-card'); " +
      "document.querySelector('#chart-mode').dispatchEvent(new Event('change'))");
    assert.equal(await evaluate("document.querySelector('[data-chart-view=HR] .chart-card') !== window.previousHumidity"), true);
    assert.equal(await evaluate("document.querySelector('[data-chart-view=TMP] .chart-card') !== window.previousTemperature"), true);
    // Application globals must not replace the browser's navigation API.
    assert.equal(await evaluate("window.history instanceof History && typeof window.history.pushState === 'function'"), true);
    await waitFor("document.querySelector('#zigbee-status').classList.contains('ok')");
    assert.equal(await evaluate("document.querySelector('#status').classList.contains('ok')"), true);
    assert.equal(await evaluate("document.querySelector('#zigbee-status').textContent"), 'MQTT Zigbee · connecté');
    await evaluate("window.zigbeeConnected = false; void status()");
    await waitFor("document.querySelector('#zigbee-status').textContent.includes('déconnecté')");
    assert.equal(await evaluate("document.querySelector('#status').classList.contains('ok')"), true);
    await evaluate("window.zigbeeConnected = true; void status()");
    await waitFor("document.querySelector('#zigbee-status').classList.contains('ok')");
    await call('Emulation.setEmulatedMedia', {features: [{name: 'prefers-reduced-motion', value: 'no-preference'}]});
    assert.equal(await evaluate("getComputedStyle(document.querySelector('.wave-layer-front')).animationName"),
      'header-wave-front');
    assert.equal(await evaluate("getComputedStyle(document.querySelector('#wave-glint-gradient')).animationName"), 'header-glint');
    assert.equal(await evaluate(`(() => {
      const gradient = document.querySelector('#wave-glint-gradient');
      const animation = gradient.getAnimations()[0];
      animation.pause(); animation.currentTime = 1000;
      const first = getComputedStyle(gradient).transform;
      animation.currentTime = 3000;
      const second = getComputedStyle(gradient).transform;
      animation.play();
      return first !== second;
    })()`), true);
    assert.equal(await evaluate("!CSS.supports('d: path(\"M0 0 L1 1\")') || " +
      "getComputedStyle(document.querySelector('.wave-contour-front')).animationName === 'header-front-shape'"), true);
    await call('Emulation.setEmulatedMedia', {features: [{name: 'prefers-reduced-motion', value: 'reduce'}]});
    assert.equal(await evaluate("getComputedStyle(document.querySelector('.wave-layer-front')).animationName"), 'none');
    assert.equal(await evaluate("getComputedStyle(document.querySelector('#wave-glint-gradient')).animationName"), 'none');
    assert.equal(await evaluate("getComputedStyle(document.querySelector('.wave-contour-front')).animationName"), 'none');
    await call('Emulation.setEmulatedMedia', {features: []});
    await evaluate("document.querySelector('[data-tab=devices]').click()");
    await waitFor("!document.querySelector('#devices').hidden");
    assert.deepEqual(await evaluate("[...document.querySelectorAll('#devices h2')].map(e => e.textContent)"),
      ['Sondes LoRaWAN', 'Sondes Zigbee']);
    await evaluate("document.querySelector('#new-zigbee').click()");
    await waitFor("document.querySelector('#zigbee-dialog').open");
    await evaluate("(() => { const s = document.querySelector('#zigbee-discovered'); s.selectedIndex = 1; s.dispatchEvent(new Event('change')); })()");
    assert.equal(await evaluate("document.querySelector('#zigbee-form [name=topic]').value"), 'salon/sonde');
    assert.equal(await evaluate("document.querySelector('#zigbee-form [name=sensorId]').value"), 'z:00124b0000000001');
    await evaluate("(() => { const s = document.querySelector('#zigbee-form [name=profile]'); s.value = 'TEST'; s.dispatchEvent(new Event('change')); })()");
    assert.equal(await evaluate("document.querySelector('#zigbee-profile-preview').textContent"), '/temperature → TMP');
    assert.equal(await evaluate("document.querySelector('#zigbee-inline-mappings') === null"), true);
    assert.equal(await evaluate("document.querySelector('#zigbee-form [name=profile]').required"), true);
    await evaluate("document.querySelector('#cancel-zigbee').click()");
    assert.equal(await evaluate("document.querySelector('#zigbee-dialog').open"), false);
    await evaluate("document.querySelector('[data-tab=history]').click()");
    await waitFor(chartVisible);
    await evaluate("window.emptyWindow = true; document.querySelector('#chart-period').value = '1'; " +
      "document.querySelector('#chart-period').dispatchEvent(new Event('change'))");
    await waitFor("!!document.querySelector('#history .chart-card svg g g path')");
    await evaluate("document.querySelector('[data-tab=administration]').click()");
    await waitFor("!document.querySelector('#mqtt').hidden");
    assert.equal(await evaluate("document.querySelector('[data-admin-tab=mqtt]').textContent"), 'MQTT LoRaWAN');
    await evaluate("document.querySelector('[data-admin-tab=recording]').click()");
    await waitFor("document.querySelector('#statistics-total').textContent === '3'");
    assert.equal(await evaluate("document.querySelector('#statistics-zigbee').textContent"), '1');
    assert.equal(await evaluate("document.querySelectorAll('#statistics-rows tr').length"), 2);
    await evaluate("document.querySelector('[data-admin-tab=quantities]').click()");
    await waitFor("!document.querySelector('#quantities').hidden");
    await evaluate("document.querySelector('#new-quantity').click()");
    await waitFor("document.querySelector('#quantity-dialog').open");
    const quantityHeight = await evaluate("document.querySelector('#quantity-dialog').getBoundingClientRect().height");
    await evaluate("document.querySelector('.quantity-icon-picker .pretty-selectbox-trigger').click()");
    await waitFor("!document.querySelector('.quantity-icon-picker .pretty-selectbox-list').hidden");
    assert.equal(await evaluate("document.querySelector('#quantity-dialog').getBoundingClientRect().height"), quantityHeight);
    assert.equal(await evaluate("getComputedStyle(document.querySelector('.quantity-icon-picker .pretty-selectbox-list')).position"), 'absolute');
    await evaluate("document.querySelector('.quantity-icon-picker .pretty-selectbox-option:nth-child(2)').click()");
    await waitFor("document.querySelector('.quantity-icon-picker .pretty-selectbox-list').hidden");
    assert.equal(await evaluate("document.querySelector('#quantity-form [name=icon]').value"), 'humidity');
    assert.equal(await evaluate("document.querySelector('#quantity-dialog').open"), true);
    assert.deepEqual(await evaluate(`(() => {
      const select = document.createElement('select');
      select.add(new Option('A', 'a')); select.add(new Option('B', 'b'));
      document.querySelector('#quantity-form').append(select);
      const picker = new PrettySelectbox(select, {placement: 'top'});
      let changes = 0; select.addEventListener('change', () => changes++);
      picker.open(); const top = picker.element.classList.contains('opens-up');
      picker.button.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowDown'}));
      picker.button.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
      picker.placement = 'bottom'; picker.open();
      const bottom = !picker.element.classList.contains('opens-up');
      const value = select.value; picker.destroy(); select.remove();
      return [top, bottom, value, changes];
    })()`), [true, true, 'b', 1]);
    await evaluate("document.querySelector('#cancel-quantity').click()");
    await evaluate("document.querySelector('[data-admin-tab=profiles]').click()");
    await waitFor("!document.querySelector('#profiles').hidden");
    await evaluate("document.querySelector('#new-profile').click()");
    await waitFor("document.querySelector('#profile-dialog').open");
    assert.equal(await evaluate("(() => { try { profileMappings.read(); return false; } catch { return true; } })()"), true);
    await evaluate("document.querySelector('#mapping-rows .mapping-path').value = '/temperature'; " +
      "document.querySelector('#mapping-rows .pretty-selectbox-trigger').click(); " +
      "document.querySelector('#mapping-rows .pretty-selectbox-option:nth-child(2)').click()");
    assert.equal(await evaluate("JSON.stringify(profileMappings.read())"), '[{"path":"/temperature","code":"TMP"}]');
    await evaluate("document.querySelector('#add-mapping').click(); document.querySelectorAll('#mapping-rows .mapping-remove')[1].click()");
    assert.equal(await evaluate("document.querySelectorAll('#mapping-rows .mapping').length"), 1);
    await evaluate("document.querySelector('#cancel-profile').click(); document.querySelector('[data-tab=devices]').click()");
    await waitFor("!document.querySelector('#devices').hidden");
    await evaluate("editZigbee({sensorId:'z:00124b0000000001', name:'Bureau', topic:'bureau', profile:'TEST'})");
    await waitFor("document.querySelector('#zigbee-dialog').open");
    assert.equal(await evaluate("document.querySelector('#zigbee-form [name=profile]').value"), 'TEST');
    assert.equal(await evaluate("document.querySelector('#zigbee-mappings') === null"), true);
    await evaluate("document.querySelector('#cancel-zigbee').click()");
    await evaluate("document.querySelector('[data-tab=history]').click()");
    await waitFor(chartVisible);
    assert.equal(await evaluate("!!document.querySelector('#chart-continuity, #chart-series-continuity')"), false);
    const loginLayout = await evaluate(`(() => {
      document.querySelectorAll('main > *').forEach(el => { el.hidden = el.id !== 'login'; });
      document.querySelector('#main-nav').hidden = true;
      document.querySelector('#session-controls').hidden = true;
      const card = document.querySelector('#login').getBoundingClientRect();
      const header = document.querySelector('header').getBoundingClientRect();
      return [card.left + card.width / 2, innerWidth / 2,
        card.top + card.height / 2, (header.bottom + innerHeight) / 2];
    })()`);
    assert.ok(Math.abs(loginLayout[0] - loginLayout[1]) < 2, String(loginLayout));
    assert.ok(Math.abs(loginLayout[2] - loginLayout[3]) < 2, String(loginLayout));
  } finally {
    socket?.close(); browser.kill();
    await new Promise(resolve => server.close(resolve));
    await rm(profile, {recursive: true, force: true, maxRetries: 10, retryDelay: 200});
  }
});
