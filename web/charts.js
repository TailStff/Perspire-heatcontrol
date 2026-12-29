'use strict';

/**
 * Dependency-free SVG time-series charts.
 *
 * The renderer accepts normalized data and returns a detached DOM element.
 * The host application owns data fetching, sizing, localization and visibility
 * state. See docs/charts.md for the public contract and integration examples.
 */
/**
 * @typedef {[number, number, number?, number?, number?]} ChartPoint
 * A timestamp, value, optional count, and optional first and last observation
 * times in the bucket. Times are epoch milliseconds.
 */
/**
 * @typedef {Object} ChartSeries
 * @property {string} id Stable identifier used by the legend.
 * @property {string} [label] Display name, defaulting to the identifier.
 * @property {string} [color] Six-digit hexadecimal color.
 * @property {'auto'|'always'} [continuity] Override the chart's gap handling.
 * @property {ChartPoint[]} points Measurements in any order.
 * @property {ChartPoint} [previous] Last observation before the visible range.
 * Used only to connect a continuous line at the left edge.
 * @property {number} [firstSampleTime] Actual first observation time in the
 * first aggregate bucket, when its timestamp represents the bucket start.
 * @property {ChartPoint} [next] First observation at or after the visible end.
 * @property {number} [lastSampleTime] Actual last observation in the final bucket.
 */
/**
 * @typedef {Object} ChartSpec
 * @property {string} title Chart heading.
 * @property {string} [unit] Unit shown with the heading and readout.
 * @property {number} from Inclusive start in epoch milliseconds.
 * @property {number} to End in epoch milliseconds, greater than from.
 * @property {number} [intervalMs] Aggregation interval used by the gap policy.
 * @property {'auto'|'always'} [continuity] Default gap handling for all series.
 * @property {boolean} [extendToEnd] Hold the last value in a live window,
 * up to the continuity limit, when no usable next observation is available.
 * @property {{min?: number, max?: number}} [bounds] Optional fixed value bounds.
 * @property {ChartSeries[]} series Series to display.
 */
/**
 * @typedef {Object} ChartView
 * @property {number} [width] Available SVG width in CSS pixels.
 * @property {'line'|'bezier'|'step'|'points'} [mode] Drawing style.
 * @property {'none'|'foreground'|'foreground-dim'} [legendHighlight] Legend hover behavior.
 * @property {number} [legendDimOpacity] Opacity of other series in foreground-dim mode, from 0 to 1.
 * @property {Set<string>} [hiddenIds] Mutable set of hidden series identifiers.
 * @property {function(ChartSpec): Node} [createIcon] Optional heading icon factory.
 * @property {function(string, boolean): void} [onVisibilityChange] Receives the ID and new visibility.
 */
const TimeSeriesCharts = (() => {
  const SVG_NS = 'http://www.w3.org/2000/svg';
  const MINUTE = 60000;
  const HOUR = 60 * MINUTE;
  const DAY = 24 * HOUR;
  const PALETTE = Object.freeze([
    '#176b87', '#bb4d26', '#6d50a0', '#247a49', '#aa3675',
    '#78601c', '#3265b2', '#8a4b35', '#007b76', '#9b3545'
  ]);
  let clipSequence = 0;

  /** Create an SVG node without interpreting text as markup. */
  function svgNode(tag, attributes = {}, text = '') {
    const node = document.createElementNS(SVG_NS, tag);
    for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, value);
    if (text !== '') node.textContent = text;
    return node;
  }

  /** Choose an unused palette color, cycling when all colors are in use. */
  function suggestColor(existing = []) {
    const used = new Set(existing.filter(value => typeof value === 'string').map(value => value.toLowerCase()));
    return PALETTE.find(color => !used.has(color)) || PALETTE[existing.length % PALETTE.length];
  }

  /** Clamp a finite opacity to the SVG range, using the fallback for invalid values. */
  function resolveDimOpacity(value, fallback = 0.5) {
    return Number.isFinite(value) ? Math.max(0, Math.min(1, value)) : fallback;
  }

  /**
   * Compute a monotone cubic path through ordered [x, y] coordinates.
   * Tangent limiting keeps the curve from overshooting local extrema.
   */
  function bezierPath(points) {
    if (!points.length) return '';
    let path = 'M ' + points[0][0] + ' ' + points[0][1];
    if (points.length === 1) return path;
    const widths = [], slopes = [], tangents = [];
    for (let i = 0; i < points.length - 1; i++) {
      const dx = points[i + 1][0] - points[i][0];
      widths.push(dx);
      slopes.push(dx > 0 ? (points[i + 1][1] - points[i][1]) / dx : 0);
    }
    tangents[0] = slopes[0];
    tangents[points.length - 1] = slopes[slopes.length - 1];
    for (let i = 1; i < points.length - 1; i++) {
      const a = slopes[i - 1], b = slopes[i];
      if (widths[i - 1] <= 0 || widths[i] <= 0 || a * b <= 0) tangents[i] = 0;
      else {
        const w1 = 2 * widths[i] + widths[i - 1], w2 = widths[i] + 2 * widths[i - 1];
        tangents[i] = (w1 + w2) / (w1 / a + w2 / b);
      }
    }
    for (let i = 0; i < slopes.length; i++) {
      if (slopes[i] === 0) { tangents[i] = 0; tangents[i + 1] = 0; continue; }
      const a = tangents[i] / slopes[i], b = tangents[i + 1] / slopes[i];
      const length = Math.hypot(a, b);
      if (length > 3) {
        tangents[i] *= 3 / length;
        tangents[i + 1] *= 3 / length;
      }
    }
    for (let i = 0; i < widths.length; i++) {
      const [x0, y0] = points[i], [x1, y1] = points[i + 1], dx = widths[i];
      if (dx <= 0) path += ' L ' + x1 + ' ' + y1;
      else path += ' C ' + (x0 + dx / 3) + ' ' + (y0 + tangents[i] * dx / 3)
        + ' ' + (x1 - dx / 3) + ' ' + (y1 - tangents[i + 1] * dx / 3)
        + ' ' + x1 + ' ' + y1;
    }
    return path;
  }

  function valueExtent(points) {
    let min = Infinity, max = -Infinity;
    for (const [, value] of points) {
      if (!Number.isFinite(value)) continue;
      min = Math.min(min, value); max = Math.max(max, value);
    }
    return [min, max];
  }

  /**
   * Find a padded value range for series with points [time, value, count?].
   * Either bound may be fixed. Empty input receives a usable default range.
   */
  function displayRange(series, bounds = {}) {
    let min = Infinity, max = -Infinity;
    for (const item of series) {
      const [low, high] = valueExtent(item.points);
      min = Math.min(min, low); max = Math.max(max, high);
    }
    if (!Number.isFinite(min) || !Number.isFinite(max)) { min = 0; max = 1; }
    const padding = (max - min) * .08 || Math.max(Math.abs(min) * .05, 1);
    min -= padding;
    max += padding;
    const fixedMin = Number.isFinite(bounds.min), fixedMax = Number.isFinite(bounds.max);
    if (fixedMin) min = bounds.min;
    if (fixedMax) max = bounds.max;
    if (min >= max) {
      if (fixedMin && !fixedMax) max = min + Math.max(Math.abs(min) * .05, 1);
      else if (fixedMax && !fixedMin) min = max - Math.max(Math.abs(max) * .05, 1);
      else { min = 0; max = 1; }
    }
    return [min, max];
  }

  /** Default gap policy, based on the median reporting interval. All values are milliseconds. */
  function defaultGapPolicy({intervalMs, usualGapMs}) {
    return 3 * Math.max(intervalMs || 0, usualGapMs || 0);
  }

  // An explicit continuity override connects observations regardless of spacing.
  const alwaysConnect = () => Infinity;

  // Bucket timestamps can differ from actual observations by up to one
  // interval. Use observation times for continuity when they are available.
  function sampleGap(left, right) {
    const last = Number.isFinite(left[4]) ? left[4] : left[0];
    const first = Number.isFinite(right[3]) ? right[3] : right[0];
    return first - last;
  }

  function usualSpacing(points) {
    const gaps = [];
    for (let i = 1; i < points.length; i++) {
      const gap = sampleGap(points[i - 1], points[i]);
      if (gap > 0) gaps.push(gap);
    }
    gaps.sort((a, b) => a - b);
    return gaps.length ? gaps[Math.floor((gaps.length - 1) / 2)] : 0;
  }

  /**
   * Cache continuity per point array for one render. Computing the median
   * requires sorting gaps; boundaries and segment splitting share that work.
   * A shifted first bucket gets its own entry when its spacing changes.
   */
  function continuityCache(intervalMs, rangeMs, gapPolicy) {
    const cache = new WeakMap();
    return points => {
      if (!cache.has(points)) {
        const usualGapMs = usualSpacing(points);
        cache.set(points, gapPolicy({intervalMs, rangeMs, usualGapMs, pointCount: points.length}));
      }
      return cache.get(points);
    };
  }
  /**
   * Split ordered points into continuous segments. A gap equal to the limit
   * remains connected. The policy receives the range, interval and median gap.
   */
  function splitSegments(points, intervalMs, rangeMs, gapPolicy = defaultGapPolicy, continuity) {
    const limit = continuity ? continuity(points) :
      gapPolicy({intervalMs, rangeMs, usualGapMs: usualSpacing(points), pointCount: points.length});
    const segments = [];
    for (const point of points) {
      const current = segments[segments.length - 1];
      if (!current || sampleGap(current[current.length - 1], point) > limit) segments.push([point]);
      else current.push(point);
    }
    return segments;
  }

  /**
   * Compute the clipped intersection at the left edge. This point is for
   * drawing only and never participates in measurement readouts.
   */
  function leadingBoundary(previous, points, start, intervalMs, rangeMs, gapPolicy = defaultGapPolicy, mode = 'line', continuity) {
    if (mode === 'points' || !previous || !points.length) return null;
    const [before, value] = previous, [first, next] = points[0];
    if (![before, value, first, next, start].every(Number.isFinite) ||
        before >= start || first <= start || first <= before) return null;
    const limit = continuity ? continuity(points) :
      gapPolicy({intervalMs, rangeMs, usualGapMs: usualSpacing(points), pointCount: points.length});
    const firstSample = Number.isFinite(points[0][3]) ? points[0][3] : first;
    if (firstSample - before > limit) return null;
    return [start, mode === 'step' ? value : value + (next - value) * (start - before) / (first - before)];
  }

  /** Position the first bucket at its first observation only when connecting
   * it to a predecessor. Original bucket timestamps remain available to readouts.
   */
  function prepareLeading(points, previous, firstSampleTime, start, intervalMs, rangeMs,
    gapPolicy = defaultGapPolicy, mode = 'line', continuity) {
    if (previous && points.length && points[0][0] === start &&
        Number.isFinite(firstSampleTime) && firstSampleTime > start && firstSampleTime <= start + (intervalMs || 0)) {
      const candidate = [[firstSampleTime, ...points[0].slice(1)], ...points.slice(1)];
      const boundary = leadingBoundary(previous, candidate, start, intervalMs, rangeMs, gapPolicy, mode, continuity);
      if (boundary) return {points: candidate, boundary};
    }
    return {points, boundary: leadingBoundary(previous, points, start, intervalMs, rangeMs, gapPolicy, mode, continuity)};
  }

  /**
   * Connect the right edge to a following observation, or hold the last value
   * in live mode for at most the allowed gap. Added points are drawing only.
   */
  function prepareTrailing(points, next, lastSampleTime, end, intervalMs, rangeMs,
    gapPolicy = defaultGapPolicy, mode = 'line', extendToEnd = false, continuity) {
    if (mode === 'points' || !points.length) return points;
    const [time, value] = points[points.length - 1];
    if (!Number.isFinite(time) || !Number.isFinite(value) || time >= end) return points;
    const last = Number.isFinite(lastSampleTime) && lastSampleTime >= time && lastSampleTime < end &&
      lastSampleTime <= time + (intervalMs || 0) ? lastSampleTime : time;
    // The final bucket can contain observations later than its timestamp.
    // Draw through the last observation without extending beyond it.
    const result = points.slice();
    if (last > time) result.push([last, value]);
    if (!next && !extendToEnd) return result;
    const limit = continuity ? continuity(points) :
      gapPolicy({intervalMs, rangeMs, usualGapMs: usualSpacing(points), pointCount: points.length});
    if (!(limit > 0) || last >= end) return result;
    let target, targetValue;
    if (next && Number.isFinite(next[0]) && Number.isFinite(next[1]) &&
        next[0] >= end && next[0] > last && next[0] - last <= limit) {
      target = end;
      targetValue = mode === 'step' ? value : value + (next[1] - value) * (end - last) / (next[0] - last);
    } else if (extendToEnd) {
      target = Math.min(end, last + limit);
      targetValue = value;
    } else return result;
    if (target <= last) return result;
    result.push([target, targetValue]);
    return result;
  }

  /**
   * Draw a window entirely between two observations when their gap is allowed.
   * The clipped endpoints are synthetic and never appear in sample readouts.
   */
  function emptyWindowBridge(previous, next, start, end, intervalMs, gapPolicy = defaultGapPolicy, mode = 'line') {
    if (mode === 'points' || !previous || !next || !(end > start)) return null;
    const [before, a] = previous, [after, b] = next;
    if (![before, a, after, b, start, end].every(Number.isFinite) ||
        before >= start || after < end || after <= before) return null;
    const limit = gapPolicy({intervalMs, rangeMs: end - start, usualGapMs: 0, pointCount: 0});
    if (after - before > limit) return null;
    const valueAt = time => mode === 'step' ? a : a + (b - a) * (time - before) / (after - before);
    return [[start, valueAt(start)], [end, valueAt(end)]];
  }

  /**
   * Find the nearest visible sample in SVG coordinates. Points are time-sorted.
   * Binary search locates the pointer's time; expanding outwards stops when
   * horizontal distance alone exceeds the best two-dimensional distance.
   * This preserves the exact nearest-point result, including across series.
   */
  function nearestPoint(series, px, py, geometry) {
    const {start, end, left, plotWidth, min, max, x, y} = geometry;
    const time = start + (px - left) / plotWidth * (end - start);
    let nearest, distance = Infinity, bestSeries = Infinity, bestIndex = Infinity;
    for (let s = 0; s < series.length; s++) {
      const item = series[s], points = item.points;
      let lo = 0, hi = points.length;
      while (lo < hi) {
        const mid = Math.floor((lo + hi) / 2);
        if (points[mid][0] < time) lo = mid + 1; else hi = mid;
      }
      let before = lo - 1, after = lo;
      while (before >= 0 || after < points.length) {
        const leftDistance = before >= 0 ? Math.abs(x(points[before][0]) - px) : Infinity;
        const rightDistance = after < points.length ? Math.abs(x(points[after][0]) - px) : Infinity;
        const index = leftDistance <= rightDistance ? before-- : after++;
        const dx = Math.min(leftDistance, rightDistance);
        if (dx * dx > distance) break;
        const [timestamp, value, count] = points[index];
        if (value < min || value > max) continue;
        const d = dx * dx + (y(value) - py) ** 2;
        if (d < distance || (d === distance && (s < bestSeries || (s === bestSeries && index < bestIndex)))) {
          distance = d; bestSeries = s; bestIndex = index;
          nearest = {series: item, time: timestamp, value, count};
        }
      }
    }
    return nearest;
  }

  /**
   * Select clock-aligned ticks for short ranges. Adjusting the local offset
   * between ticks accounts for daylight-saving changes without looping backward.
   */
  function shortTimeTicks(start, end, width) {
    const steps = [1000, 5000, 10000, 15000, 30000, MINUTE, 2 * MINUTE, 5 * MINUTE,
      10 * MINUTE, 15 * MINUTE, 30 * MINUTE, HOUR, 2 * HOUR, 3 * HOUR, 4 * HOUR,
      6 * HOUR, 8 * HOUR, 12 * HOUR, DAY, 2 * DAY, 7 * DAY];
    const intervals = Math.max(2, Math.min(16, Math.floor(width / 95)));
    const step = steps.find(value => value >= (end - start) / intervals) || DAY;
    const offset = time => new Date(time).getTimezoneOffset() * MINUTE;
    let tick = Math.ceil((start - offset(start)) / step) * step + offset(start);
    if (tick < start) tick += step;
    const ticks = [];
    while (tick <= end && ticks.length < 24) {
      ticks.push(tick);
      const next = tick + step, adjusted = next + offset(next) - offset(tick);
      tick = adjusted > tick ? adjusted : next;
    }
    return {ticks: ticks.length ? ticks : [start, end], seconds: step < MINUTE};
  }

  /**
   * Prepare normalized samples, continuous drawing segments and value bounds.
   * Shared by full charts and compact overviews. The input is never mutated.
   * Synthetic boundary points remain separate from the samples used for readouts.
   */
  function prepareSeries(spec, {mode = 'line', gapPolicy = defaultGapPolicy} = {}) {
    const start = spec.from, end = spec.to;
    const series = spec.series.map((item, index) => ({
      id: item.id, label: item.label || item.id,
      color: /^#[0-9a-f]{6}$/i.test(item.color || '') ? item.color : PALETTE[index % PALETTE.length],
      // filter already creates a copy; sorting never mutates caller data.
      points: item.points.filter(([time, value]) => Number.isFinite(time) && Number.isFinite(value) &&
        time >= start && time <= end).sort((a, b) => a[0] - b[0]),
      previous: item.previous, firstSampleTime: item.firstSampleTime,
      next: item.next, lastSampleTime: item.lastSampleTime,
      connectAlways: (item.continuity ?? spec.continuity) === 'always'
    }));
    const continuity = continuityCache(spec.intervalMs, end - start, gapPolicy);
    for (const item of series) {
      const policy = item.connectAlways ? alwaysConnect : gapPolicy;
      item.continuity = item.connectAlways ? alwaysConnect : continuity;
      if (!item.points.length) {
        item.bridge = emptyWindowBridge(item.previous, item.next, start, end, spec.intervalMs, policy, mode);
        if (!item.bridge) continue;
        item.leadingPoints = item.plotPoints = item.bridge;
      } else {
        const leading = prepareLeading(item.points, item.previous, item.firstSampleTime, start,
          spec.intervalMs, end - start, policy, mode, item.continuity);
        item.leadingPoints = leading.points;
        item.plotPoints = prepareTrailing(leading.points, item.next, item.lastSampleTime, end,
          spec.intervalMs, end - start, policy, mode, spec.extendToEnd, item.continuity);
        item.boundary = leading.boundary;
      }
      // Build the same clipped segments for the main chart and its overview.
      // Synthetic boundary points are only used for drawing.
      if (mode !== 'points') {
        item.segments = item.bridge ? [item.bridge.slice()] :
          splitSegments(item.leadingPoints, spec.intervalMs, end - start, gapPolicy, item.continuity);
        item.segments[item.segments.length - 1].push(...item.plotPoints.slice(item.leadingPoints.length));
        if (item.boundary) item.segments[0].unshift(item.boundary);
      }
      // Cache the extrema so legend toggles can rescale without scanning
      // or copying the full point arrays again.
      let [min, max] = valueExtent(item.plotPoints);
      if (item.boundary) {
        min = Math.min(min, item.boundary[1]); max = Math.max(max, item.boundary[1]);
      }
      item.extent = [[0, min], [0, max]];
    }
    return {series: series.filter(item => item.points.length || item.bridge)};
  }

  /** Build locale-aware default formatters; individual functions can be overridden. */
  function createFormatters(locale) {
    // Defer Intl construction until a default formatter is actually used.
    const dateFormatter = options => {
      let formatter;
      return value => (formatter ||= new Intl.DateTimeFormat(locale, options)).format(value);
    };
    const time = dateFormatter({hour: '2-digit', minute: '2-digit'});
    const seconds = dateFormatter({hour: '2-digit', minute: '2-digit', second: '2-digit'});
    const date = dateFormatter({day: 'numeric', month: 'short'});
    const year = dateFormatter({day: 'numeric', month: 'short', year: 'numeric'});
    const axis = dateFormatter({day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit'});
    const axisYear = dateFormatter({day: 'numeric', month: 'short', year: 'numeric', hour: '2-digit', minute: '2-digit'});
    const full = dateFormatter({dateStyle: 'medium', timeStyle: 'medium'});
    let number;
    return {
      time: (value, withSeconds) => (withSeconds ? seconds : time)(value),
      date: (value, withYear) => (withYear ? year : date)(value),
      axis: (value, withYear) => (withYear ? axisYear : axis)(value),
      full,
      number: value => (number ||= new Intl.NumberFormat(locale, {maximumFractionDigits: 3})).format(value)
    };
  }

  /**
   * Create a renderer with optional locale, formatters, labels, gap policy and
   * legendHighlight behavior. The view can override the default highlight mode
   * and legendDimOpacity (0 to 1, default 0.5).
   * Rendering is synchronous; fetching and resize observation belong to the host.
   */
  function createRenderer(options = {}) {
    const format = {...createFormatters(options.locale), ...options.formatters};
    const labels = {
      empty: 'No data for this selection.', hint: 'Move over the chart to inspect a value.',
      allHidden: 'All series are hidden.', show: 'Show series', hide: 'Hide series',
      readout: ({series, time, value, count, unit}) =>
        [series.label, format.full(time), format.number(value) + (unit ? ' ' + unit : ''),
          count == null ? '' : count + ' sample(s)'].filter(Boolean).join(' · '),
      ...options.labels
    };
    const gapPolicy = options.gapPolicy || defaultGapPolicy;
    const defaultDimOpacity = resolveDimOpacity(options.legendDimOpacity);

    /** Draw value and time axes using the configured formatters. */
    function renderAxes(svg, geometry) {
      const {min, max, x, y, left, right, top, height, width, bottom, plotWidth, start, end} = geometry;
      for (let i = 0; i <= 4; i++) {
        const value = min + (max - min) * i / 4, py = y(value);
        svg.append(svgNode('line', {x1: left, x2: width - right, y1: py, y2: py, class: 'chart-grid'}));
        svg.append(svgNode('text', {x: left - 9, y: py + 4, 'text-anchor': 'end', class: 'chart-label'}, format.number(value)));
      }
      const showYear = new Date(start).getFullYear() !== new Date(end).getFullYear();
      const verticalTick = time => {
        const px = x(time);
        svg.append(svgNode('line', {x1: px, x2: px, y1: top, y2: height - bottom, class: 'chart-grid'}));
        return px;
      };
      if (end - start <= 7 * DAY) {
        const {ticks, seconds} = shortTimeTicks(start, end, plotWidth);
        for (const time of ticks) {
          const labelX = Math.max(42, Math.min(width - 42, verticalTick(time)));
          svg.append(svgNode('text', {x: labelX, y: height - bottom + 17, 'text-anchor': 'middle', class: 'chart-label'}, format.time(time, seconds)));
          svg.append(svgNode('text', {x: labelX, y: height - bottom + 33, 'text-anchor': 'middle', class: 'chart-label'}, format.date(time, showYear)));
        }
      } else {
        const count = width < 440 ? 1 : width < 700 ? 2 : 4;
        for (let i = 0; i <= count; i++) {
          const time = start + (end - start) * i / count, px = verticalTick(time);
          svg.append(svgNode('text', {x: px, y: height - bottom + 20,
            'text-anchor': i === 0 ? 'start' : i === count ? 'end' : 'middle', class: 'chart-label'}, format.axis(time, showYear)));
        }
      }

    }

    /** Draw the visible series inside a clipped plotting area. */
    function renderPlot(svg, visible, geometry, mode) {
      const {x, y, left, top, plotWidth, plotHeight} = geometry;
      // Each SVG needs a unique clip ID, including during detached re-renders.
      const clipId = 'chart-plot-clip-' + (++clipSequence);
      const defs = svgNode('defs'), clip = svgNode('clipPath', {id: clipId});
      clip.append(svgNode('rect', {x: left, y: top, width: plotWidth, height: plotHeight}));
      defs.append(clip);
      svg.append(defs);
      const plot = svgNode('g', {'clip-path': 'url(#' + clipId + ')'});
      svg.append(plot);
      const groups = new Map();
      for (const item of visible) {
        // A group lets the legend raise or dim a whole series without redrawing it.
        const group = svgNode('g');
        groups.set(item.id, group);
        plot.append(group);
        if (mode === 'points') {
          // Small series retain individual circles. Batch larger series into
          // SVG paths to avoid creating one DOM node per measurement.
          const batchSize = 2000, radius = 3;
          if (item.points.length <= 1000) {
            for (const [time, value] of item.points)
              group.append(svgNode('circle', {cx: x(time), cy: y(value), r: radius, fill: item.color}));
          } else {
            for (let offset = 0; offset < item.points.length; offset += batchSize) {
              const dots = [];
              for (let i = offset; i < Math.min(offset + batchSize, item.points.length); i++) {
                const [time, value] = item.points[i], cx = x(time), cy = y(value);
                dots.push('M ' + (cx - radius) + ' ' + cy + ' a ' + radius + ' ' + radius +
                  ' 0 1 0 ' + (2 * radius) + ' 0 a ' + radius + ' ' + radius + ' 0 1 0 ' + (-2 * radius) + ' 0');
              }
              group.append(svgNode('path', {d: dots.join(' '), fill: item.color}));
            }
          }
          continue;
        }
        for (const segment of item.segments) {
          const coordinates = segment.map(([time, value]) => [x(time), y(value)]);
          if (coordinates.length > 1) {
            let path = 'M ' + coordinates[0][0] + ' ' + coordinates[0][1];
            if (mode === 'bezier') path = bezierPath(coordinates);
            else for (const [px, py] of coordinates.slice(1))
              path += mode === 'step' ? ' H ' + px + ' V ' + py : ' L ' + px + ' ' + py;
            group.append(svgNode('path', {d: path, fill: 'none', stroke: item.color, 'stroke-width': 2.3, 'stroke-linejoin': 'round'}));
          } else {
            for (const [px, py] of coordinates) group.append(svgNode('circle', {cx: px, cy: py, r: 3, fill: item.color}));
          }
        }
      }
      const marker = svgNode('circle', {r: 5, class: 'chart-marker', visibility: 'hidden'});
      plot.append(marker);
      return {marker, plot, groups};
    }

    /**
     * Restore the original series order before raising the active series.
     * The marker stays above every series. Hidden series have no group.
     */
    function highlightSeries(plot, groups, marker, activeId, previousId, behavior, dimOpacity) {
      if (activeId === previousId || behavior === 'none') return;
      // Restore only the previously raised group to its original position.
      // Other groups already retain their relative order.
      if (groups.has(previousId)) {
        let next = marker, found = false;
        for (const [id, group] of groups) {
          if (found) { next = group; break; }
          if (id === previousId) found = true;
        }
        plot.insertBefore(groups.get(previousId), next);
      }
      for (const [id, group] of groups) {
        group.setAttribute('opacity', behavior === 'foreground-dim' && activeId != null && id !== activeId ? String(dimOpacity) : '1');
      }
      if (activeId != null && groups.has(activeId)) plot.insertBefore(groups.get(activeId), marker);
    }

    /**
     * Highlight on mouse/pen hover and keyboard-visible focus. Touch input keeps
     * the existing tap-to-toggle behavior without leaving a highlight behind.
     */
    function bindLegendHighlight(button, id, behavior, setActive) {
      if (behavior === 'none') return;
      button.addEventListener('pointerenter', event => {
        if (event.pointerType !== 'touch') setActive('hover', id);
      });
      button.addEventListener('pointerleave', () => setActive('hover', null));
      button.addEventListener('pointercancel', () => setActive('hover', null));
      button.addEventListener('focus', () => {
        if (button.matches(':focus-visible')) setActive('focus', id);
      });
      button.addEventListener('blur', () => setActive('focus', null));
      button.addEventListener('pointerdown', () => setActive('focus', null));
    }

    /** Render accessible legend controls and preserve focus after a toggle. */
    function renderLegend(card, series, hiddenIds, view, plotState, rerender) {
      const legend = document.createElement('div');
      legend.className = 'chart-legend';
      const requested = view.legendHighlight ?? options.legendHighlight ?? 'none';
      const behavior = ['foreground', 'foreground-dim'].includes(requested) ? requested : 'none';
      const dimOpacity = resolveDimOpacity(view.legendDimOpacity, defaultDimOpacity);
      let hovered = null, focused = null, activeId = null;
      const setActive = (source, id) => {
        if (source === 'hover') hovered = id; else focused = id;
        const active = hovered ?? focused;
        const nextId = plotState.groups.has(active) ? active : null;
        highlightSeries(plotState.plot, plotState.groups, plotState.marker,
          nextId, activeId, behavior, dimOpacity);
        activeId = nextId;
      };
      for (const item of series) {
        const hidden = hiddenIds.has(item.id);
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'chart-legend-button';
        button.classList.toggle('is-muted', hidden);
        button.dataset.device = item.id;
        button.setAttribute('aria-pressed', String(!hidden));
        button.title = (hidden ? labels.show : labels.hide) + ' · ' + item.label;
        const swatch = svgNode('svg', {viewBox: '0 0 16 16', width: 16, height: 16, 'aria-hidden': 'true'});
        swatch.append(svgNode('circle', {cx: 8, cy: 8, r: 6, fill: hidden ? '#9aa5ae' : item.color}));
        button.append(swatch, document.createTextNode(item.label));
        if (!hidden) bindLegendHighlight(button, item.id, behavior, setActive);
        button.onclick = () => {
          if (hidden) hiddenIds.delete(item.id); else hiddenIds.add(item.id);
          if (view.onVisibilityChange) view.onVisibilityChange(item.id, !hidden);
          const replacement = rerender();
          card.replaceWith(replacement);
          [...replacement.querySelectorAll('.chart-legend-button')]
            .find(node => node.dataset.device === item.id)?.focus({preventScroll: true});
        };
        legend.append(button);
      }
      card.append(legend);
    }

    /** Attach a readout for the nearest visible sample. */
    function attachReadout(card, svg, marker, visible, geometry, spec) {
      const {width, height, x, y} = geometry;
      const output = document.createElement('p');
      output.className = 'chart-readout';
      output.textContent = visible.length ? labels.hint : labels.allHidden;
      card.append(output);
      let frame = null, pointer = null, last = null;
      function update() {
        frame = null;
        if (!pointer) return;
        const rect = svg.getBoundingClientRect();
        if (!rect.width || !rect.height) return;
        const px = (pointer.x - rect.left) * width / rect.width;
        const py = (pointer.y - rect.top) * height / rect.height;
        const nearest = nearestPoint(visible, px, py, geometry);
        if (!nearest) return;
        // Avoid DOM writes and locale formatting while the same sample is active.
        if (last && last.series === nearest.series && last.time === nearest.time &&
            last.value === nearest.value && last.count === nearest.count) return;
        last = nearest;
        marker.setAttribute('cx', x(nearest.time));
        marker.setAttribute('cy', y(nearest.value));
        marker.setAttribute('fill', nearest.series.color);
        marker.setAttribute('visibility', 'visible');
        output.textContent = labels.readout({...nearest, unit: spec.unit || ''});
      }
      svg.addEventListener('pointermove', event => {
        pointer = {x: event.clientX, y: event.clientY};
        if (frame !== null) return;
        // Coalesce high-frequency pointer events into one update per frame.
        if (typeof requestAnimationFrame === 'function') frame = requestAnimationFrame(update);
        else update();
      });
      svg.addEventListener('pointerleave', () => {
        pointer = null; last = null;
        if (frame !== null && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame);
        frame = null;
        marker.setAttribute('visibility', 'hidden');
      });
    }

    /**
     * Render a detached chart card. Legend buttons update the supplied hiddenIds
     * set, which can be reused across refreshes or cleared when settings change.
     * @param {ChartSpec} spec
     * @param {ChartView} [view]
     * @returns {HTMLElement}
     */
    function render(spec, view = {}, prepared) {
      const card = document.createElement('article');
      card.className = 'chart-card';
      const title = document.createElement('h3');
      if (view.createIcon) {
        const icon = view.createIcon(spec);
        if (icon) title.append(icon);
      }
      const titleText = spec.title + (spec.unit ? ' (' + spec.unit + ')' : '');
      const label = document.createElement('span');
      label.textContent = titleText;
      title.append(label);
      card.append(title);

      const start = spec.from, end = spec.to;
      if (!Number.isFinite(start) || !Number.isFinite(end) || end <= start) {
        throw new RangeError('The chart requires a valid increasing time range.');
      }
      const hiddenIds = view.hiddenIds || new Set();
      prepared ||= prepareSeries(spec, {mode: view.mode, gapPolicy});
      const {series} = prepared;
      if (!series.length) {
        const empty = document.createElement('p');
        empty.textContent = labels.empty;
        card.append(empty);
        return card;
      }

      const visible = series.filter(item => !hiddenIds.has(item.id));
      const scaleSeries = (visible.length ? visible : series).map(item => ({points: item.extent}));
      const [min, max] = displayRange(scaleSeries, spec.bounds);
      const width = Math.max(240, Math.round(view.width || 880));
      const compact = width < 600;
      const height = compact ? 250 : 300, left = compact ? 58 : 75, right = compact ? 12 : 22;
      const top = 16, bottom = 48, plotWidth = width - left - right, plotHeight = height - top - bottom;
      const x = time => left + (time - start) / (end - start) * plotWidth;
      const y = value => top + (max - value) / (max - min) * plotHeight;
      const svg = svgNode('svg', {viewBox: '0 0 ' + width + ' ' + height, role: 'img', 'aria-label': titleText});
      const geometry = {min, max, x, y, left, right, top, bottom, width, height,
        plotWidth, plotHeight, start, end};
      renderAxes(svg, geometry);
      const plotState = renderPlot(svg, visible, geometry, view.mode || 'line');
      const wrap = document.createElement('div');
      wrap.className = 'chart-scroll';
      wrap.append(svg);
      card.append(wrap);

      // A visibility callback may change the input data, so prepare afresh
      // in that case. The SVG is redrawn to keep automatic Y bounds correct.
      renderLegend(card, series, hiddenIds, view, plotState, () =>
        render(spec, {...view, hiddenIds}, view.onVisibilityChange ? undefined : prepared));
      attachReadout(card, svg, plotState.marker, visible, geometry, spec);
      return card;
    }
    return {render};
  }

  return {createRenderer, prepareSeries, suggestColor, bezierPath, displayRange, splitSegments, leadingBoundary, prepareLeading, prepareTrailing,
    emptyWindowBridge, nearestPoint,
    shortTimeTicks, defaultGapPolicy};
})();

// CommonJS support allows the pure helpers to be tested with Node.js.
if (typeof module !== 'undefined' && module.exports) module.exports = TimeSeriesCharts;
