'use strict';
// Display dates in the browser's locale and time zone. API timestamps stay UTC.
const HeatLocale = (() => {
  const axisFormat = new Intl.DateTimeFormat(undefined, {
    month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit'
  });
  const axisYearFormat = new Intl.DateTimeFormat(undefined, {
    year: 'numeric', month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit'
  });
  const axisTimeFormat = new Intl.DateTimeFormat(undefined, {hour: '2-digit', minute: '2-digit'});
  const axisSecondsFormat = new Intl.DateTimeFormat(undefined, {hour: '2-digit', minute: '2-digit', second: '2-digit'});
  const axisDateFormat = new Intl.DateTimeFormat(undefined, {day: 'numeric', month: 'short'});
  const axisDateYearFormat = new Intl.DateTimeFormat(undefined, {day: 'numeric', month: 'short', year: 'numeric'});
  const recentFormat = new Intl.DateTimeFormat(undefined, {
    month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', second: '2-digit'
  });
  const fullFormat = new Intl.DateTimeFormat(undefined, {
    year: 'numeric', month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit',
    second: '2-digit', timeZoneName: 'short'
  });
  const timeZone = fullFormat.resolvedOptions().timeZone || 'local';
  const pad = (n, width = 2) => String(n).padStart(width, '0');
  function localInputValue(value) {
    const d = new Date(value);
    if (!Number.isFinite(d.getTime())) return '';
    return pad(d.getFullYear(), 4) + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate()) +
      'T' + pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':' + pad(d.getSeconds());
  }
  function parseLocalInput(value) {
    const match = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2})(?::(\d{2}))?$/.exec(value);
    if (!match) return NaN;
    const d = new Date(value);
    const [, year, month, day, hour, minute, second = '0'] = match;
    if (!Number.isFinite(d.getTime()) || d.getFullYear() !== Number(year) ||
        d.getMonth() + 1 !== Number(month) || d.getDate() !== Number(day) ||
        d.getHours() !== Number(hour) || d.getMinutes() !== Number(minute) || d.getSeconds() !== Number(second))
      return NaN;
    return d.getTime();
  }
  return {
    timeZone, localInputValue, parseLocalInput,
    axis: (value, includeYear = false) => (includeYear ? axisYearFormat : axisFormat).format(value),
    axisTime: (value, seconds = false) => (seconds ? axisSecondsFormat : axisTimeFormat).format(value),
    axisDate: (value, includeYear = false) => (includeYear ? axisDateYearFormat : axisDateFormat).format(value),
    recent: value => recentFormat.format(value),
    full: value => fullFormat.format(value)
  };
})();
