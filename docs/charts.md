# Time-series charts

`web/charts.js` is a dependency-free SVG renderer. It can be copied into another browser project. It has no Heat Control API, DOM ID, icon path or application-state dependency. Heat Control configures it in `web/chart-adapter.js`.

## Integration

Load `charts.js` before the application script. The script exposes `TimeSeriesCharts` in the browser's global lexical scope. Node.js can also load its pure helpers with `require`.

```js
const renderer = TimeSeriesCharts.createRenderer({locale: 'en-GB'});
const hiddenIds = new Set();
const spec = {
  title: 'Room temperature',
  unit: '°C',
  from: Date.parse('2026-01-01T00:00:00Z'),
  to: Date.parse('2026-01-02T00:00:00Z'),
  intervalMs: 60000,
  bounds: {min: 0, max: 40},
  series: [{
    id: 'room-1',
    label: 'Living room',
    color: '#176b87',
    points: [
      [Date.parse('2026-01-01T08:00:00Z'), 20.5, 3],
      [Date.parse('2026-01-01T09:00:00Z'), 21.1, 2]
    ]
  }]
};
const container = document.getElementById('chart');
container.replaceChildren(renderer.render(spec, {
  width: container.clientWidth, mode: 'line', hiddenIds
}));
```

The host owns data fetching, resize observation and refresh scheduling. Render again with the same `hiddenIds` set to retain legend selections. Clear the set to reset them. The returned element is detached until the host inserts it.

## Data and options

- `from`, `to` and point timestamps are Unix epoch milliseconds. `to` must be greater than `from`.
- Each series has a unique string `id`, optional `label` and optional six-digit hex `color`. Points are `[timestamp, value, count?, firstSampleTime?, lastSampleTime?]` tuples. Invalid and out-of-range points are ignored; input arrays are copied and sorted. The last two entries let gap detection use the actual time between observations in adjacent buckets.
- A series may supply `previous`, the last raw observation before `from`, and `firstSampleTime`, the first observation time within the first aggregate bucket. For line, step and Bézier modes, the renderer uses these to connect the left edge when the gap policy permits. Linear and Bézier views interpolate the boundary value, while step mode holds the previous value. Point mode and readouts retain the original bucket values and timestamps.
- A series may also supply `next`, the first raw observation at or after `to`, and `lastSampleTime`, the last observation time in the final bucket. The renderer interpolates the right edge when continuity permits. Set `extendToEnd: true` on the chart spec to hold the last value for at most the allowed gap when a following observation cannot be used. Synthetic drawing points do not appear in readouts.
- An empty `points` array can still draw a continuous segment when both `previous` and `next` bracket the window and their gap is allowed. Point mode remains empty, and interpolated values do not appear in readouts.
- `bounds.min` and `bounds.max` are optional. Automatic bounds include padding.
- View options include `width`, `mode` (`line`, `bezier`, `step`, `points`), `hiddenIds`, `createIcon(spec)` and `onVisibilityChange(id, visible)`.
- `legendHighlight` can be set on the renderer or overridden per view. Its default is `none`.
- `legendDimOpacity` sets the opacity of other series in `foreground-dim` mode. It defaults to `0.5` and accepts values from `0` (invisible) to `1` (opaque). Finite values outside this range are clamped. Invalid values fall back to the renderer setting.
- Renderer options include `locale`, `formatters`, `labels` and `gapPolicy`. Formatter keys are `time`, `date`, `axis`, `full` and `number`. Label keys are `empty`, `hint`, `allHidden`, `show`, `hide` and `readout`.
- `gapPolicy({intervalMs, rangeMs, usualGapMs, pointCount})` returns the maximum connected gap in milliseconds. The default uses three times the larger of the aggregation interval and median positive sample spacing. `pointCount` lets applications ignore unreliable cadence estimates for short series.
- Set `continuity: 'always'` on the chart spec to connect successive observations regardless of the gap. The default is `'auto'`, which uses `gapPolicy`. A series can override the chart setting with its own `continuity`. Point mode remains unchanged. This option also applies to connections at the window boundaries.

## Styling and behavior

The renderer emits `chart-card`, `chart-scroll`, `chart-grid`, `chart-label`, `chart-marker`, `chart-legend`, `chart-legend-button` and `chart-readout` classes. Copy the corresponding rules from `web/style.css` or provide your own. Legend buttons toggle individual series and expose their state through `aria-pressed`. Pointer movement shows the nearest visible sample.

### Legend highlighting

The `legendHighlight` option controls the temporary emphasis of visible series.

| Value | Behavior |
| --- | --- |
| `none` | Leave the plot unchanged. |
| `foreground` | Draw the hovered series above the other series. |
| `foreground-dim` | Raise the hovered series and apply `legendDimOpacity` to the others. |

The original order and opacity return when the pointer leaves the legend button. Keyboard-visible focus also highlights a series. Touch taps retain the normal visibility toggle. Hidden series stay hidden and do not trigger highlighting.

```js
const renderer = TimeSeriesCharts.createRenderer({
  legendHighlight: 'foreground-dim', legendDimOpacity: 0.25
});
// Override for a particular chart.
const card = renderer.render(spec, {legendDimOpacity: 0.4});
```

Heat Control always uses `foreground-dim` with `legendDimOpacity` set to `0.25` in its adapter.

Heat Control applies a four-hour maximum connected gap for a 24-hour view. Other ranges use a four-hour minimum and a dynamic threshold based on the aggregation interval and, with at least four points, the estimated sample spacing.

Heat Control automatically uses `always` for the quantity with code `BAT` and `auto` for all others. The icon does not affect continuity. There is no continuity setting in the application interface. The overview and zoomed chart use the same rule.

## Rendering and performance

`TimeSeriesCharts.prepareSeries(spec, {mode, gapPolicy})` is available for
compact previews and other custom renderers. It returns `{series}` with
sorted sample `points`, drawing `segments` for line, step and Bézier modes,
and `extent` for calculating the value range with `displayRange`. Pass the
same gap policy and continuity settings used by the full chart. Point mode
uses the original samples and omits synthetic segments. The input is not modified.

- Each render prepares sorted series, boundary points and value extrema once. Legend toggles reuse that snapshot and recalculate the visible Y range. When `onVisibilityChange` is supplied, the input is prepared again because the callback may change it.
- Gap thresholds are cached per point array for the lifetime of a render. A shifted boundary bucket can require a separate calculation. Custom `gapPolicy` functions should be deterministic for the same arguments.
- Pointer moves are coalesced with `requestAnimationFrame`. The nearest-point search binary-searches the time-sorted samples, then checks neighboring samples until horizontal distance alone exceeds the best two-dimensional distance. The worst case still scans a series.
- Point mode batches large series into SVG paths to limit DOM nodes. Readouts continue to use the original samples.
- Boundary points are for drawing only. Automatic Y bounds include them, while readouts use the original aggregate timestamps and values.

## Tests

Run `node --test heat-control/tests/charts.test.js` from the workspace root. The tests cover interpolation, bounds, gap policy, tick generation, drawing modes, legend state and highlighting.
