'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {spawnSync} = require('node:child_process');

if (!process.env.HEAT_LOCALE_TEST_CHILD) {
  for (const zone of ['UTC', 'Europe/Paris', 'America/New_York']) {
    const result = spawnSync(process.execPath, [__filename], {
      env: {...process.env, TZ: zone, HEAT_LOCALE_TEST_CHILD: '1'}, encoding: 'utf8'
    });
    if (result.status !== 0) throw new Error(result.stderr || result.error?.message || 'Échec du test');
  }
  console.log('Tests des dates locales réussis.');
} else {
  const source = fs.readFileSync(path.join(__dirname, '../web/locale.js'), 'utf8');
  const locale = vm.runInNewContext(source + '\nHeatLocale');
  const instant = Date.parse('2026-01-15T12:34:56Z');
  assert.equal(locale.parseLocalInput(locale.localInputValue(instant)), instant);
  assert.equal(locale.recent(instant), new Intl.DateTimeFormat(undefined, {
    month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', second: '2-digit'
  }).format(instant));
  assert.ok(Number.isNaN(locale.parseLocalInput('2026-02-30T12:00')));
  if (process.env.TZ === 'America/New_York') {
    assert.equal(locale.localInputValue(instant), '2026-01-15T07:34:56');
    assert.ok(Number.isNaN(locale.parseLocalInput('2026-03-08T02:30')));
  }
  if (process.env.TZ === 'Europe/Paris')
    assert.equal(locale.localInputValue(instant), '2026-01-15T13:34:56');
}
