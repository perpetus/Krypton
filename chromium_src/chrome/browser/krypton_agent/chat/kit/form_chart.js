import {chart} from './chart.js';
import {button, element, header, prose} from './form_parts.js';

// Names this long stand better beside their bars than below them.
const LONG_LABEL = 14;
const ROW_HEIGHT = 34;

const plain = new Intl.NumberFormat(undefined, {maximumFractionDigits: 2});

function withUnit(value, unit) {
  const number = plain.format(value);
  if (!unit) return number;
  return /^[%\u00b0\u2030]/.test(unit) ? number + unit : `${number} ${unit}`;
}

function dataset(kind, {name, values}, labels) {
  const common = {label: name, data: values};
  if (kind === 'bar') {
    return {...common, borderRadius: 4, maxBarThickness: 40, categoryPercentage: .76, barPercentage: .92};
  }
  const area = kind === 'area';
  return {
    ...common,
    ...(area && {
      fill: 'origin',
      backgroundColor: ({dataset}) => `color-mix(in srgb, ${dataset.borderColor} 18%, transparent)`,
    }),
    borderWidth: 2,
    cubicInterpolationMode: 'monotone',
    pointRadius: labels.length > 16 ? 0 : 3,
    pointHoverRadius: 5,
    pointHitRadius: 12,
    pointBackgroundColor: ({dataset}) => dataset.borderColor,
  };
}

function table({title, labels, series}, unit) {
  const head = element('tr', {}, element('td'),
                       ...series.map(({name}) => element('th', {scope: 'col', dir: 'auto'}, name)));
  const rows = labels.map((label, index) => element(
      'tr', {}, element('th', {scope: 'row', dir: 'auto'}, label),
      ...series.map(({values}) => element('td', {class: 'kr-number'}, withUnit(values[index], unit)))));
  return element('div', {class: 'kr-chart-table', tabindex: '0', role: 'region', 'aria-label': title},
                 element('table', {}, element('thead', {}, head), element('tbody', {}, ...rows)));
}

export function chartForm(data) {
  const {title, kind, unit, labels, series, note} = data;
  const sideways = kind === 'bar' && series.length === 1 && labels.length <= 16 &&
      labels.some(label => label.length > LONG_LABEL);
  const canvas = element('canvas', {role: 'img', 'aria-label': title});
  const plot = element('div', {class: 'kr-chart-plot'}, canvas);
  if (sideways) plot.style.blockSize = `${labels.length * ROW_HEIGHT + 40}px`;
  const numbers = table(data, unit);
  numbers.hidden = true;
  // The same numbers as a table, for everyone who would rather read them.
  const switcher = button('Table', () => {
    numbers.hidden = !numbers.hidden;
    plot.hidden = !numbers.hidden;
    switcher.textContent = numbers.hidden ? 'Table' : 'Chart';
  }, {className: 'kr-form-quiet'});

  const values = {
    beginAtZero: kind !== 'line',
    border: {display: false},
    ticks: {maxTicksLimit: 6, callback: value => plain.format(value)},
  };
  const names = {grid: {display: false}, ticks: {maxRotation: 0, autoSkipPadding: 16}};
  // A chart measures its box, so it has to be on the page first.
  requestAnimationFrame(() => chart(canvas, {
    type: kind === 'bar' ? 'bar' : 'line',
    data: {labels, datasets: series.map(row => dataset(kind, row, labels))},
    options: {
      indexAxis: sideways ? 'y' : 'x',
      interaction: {mode: 'index', axis: sideways ? 'y' : 'x', intersect: false},
      scales: sideways ? {x: values, y: {...names, ticks: {autoSkip: false}}} : {x: names, y: values},
      plugins: {
        legend: {
          // One series is what the title says already.
          display: series.length > 1,
          position: 'bottom',
          labels: {usePointStyle: true, pointStyle: 'rectRounded', boxWidth: 8, boxHeight: 8, padding: 16},
        },
        tooltip: {
          padding: 10,
          usePointStyle: true,
          callbacks: {
            label: ({dataset, raw}) => ` ${dataset.label}: ${withUnit(raw, unit)}`,
          },
        },
      },
    },
  }, {datasetColors: true}));
  return [header(title, switcher), unit ? prose('p', 'kr-muted kr-chart-unit', `In ${unit}`) : null,
          plot, numbers, prose('p', 'kr-muted kr-form-note', note)];
}
