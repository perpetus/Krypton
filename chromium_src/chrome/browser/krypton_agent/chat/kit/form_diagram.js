import {layOut} from './diagram_layout.js';
import {element, header, prose} from './form_parts.js';

const LAYER_GAP = 40;
const LABEL_GAP = 64;
// Below this size the text gets hard to read, and the diagram scrolls.
const SMALLEST_SCALE = .75;
const ARROW = 7;

const svgNode = (tag, attributes) => {
  const node = document.createElementNS('http://www.w3.org/2000/svg', tag);
  for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, value);
  return node;
};

function nodeBox({label, detail, group}, groups) {
  const box = element('li', {class: 'kr-diagram-node'},
                      group ? prose('span', 'kr-diagram-group', group) : null,
                      prose('span', 'kr-diagram-label', label), prose('span', 'kr-muted', detail));
  const place = groups.indexOf(group);
  if (place >= 0) box.style.setProperty('--kr-diagram-color', `var(--kr-chart-series-${place % 4 + 1})`);
  return box;
}

// A curve that leaves and arrives along the direction of the diagram.
function curve(points, down) {
  const at = ({main, cross}) => down ? `${cross} ${main}` : `${main} ${cross}`;
  return points.slice(1).reduce((path, to, index) => {
    const from = points[index];
    const bend = (to.main - from.main) / 2;
    return `${path}C${at({main: from.main + bend, cross: from.cross})} ${
        at({main: to.main - bend, cross: to.cross})} ${at(to)}`;
  }, `M${at(points[0])}`);
}

function arrowHead({main, cross}, before, down) {
  const back = Math.sign(main - before.main) * ARROW;
  const at = (along, across) => down ? `${across} ${along}` : `${along} ${across}`;
  return `M${at(main, cross)}L${at(main - back, cross - ARROW * .55)}L${at(main - back, cross + ARROW * .55)}Z`;
}

export function diagram({title, nodes, edges, direction}) {
  const groups = [...new Set(nodes.map(node => node.group).filter(Boolean))];
  const boxes = new Map(nodes.map(node => [node.id, nodeBox(node, groups)]));
  const names = new Map(nodes.map(node => [node.id, node.label]));
  const labels = new Map(edges.filter(edge => edge.label && edge.from !== edge.to).map(
      edge => [edge, prose('span', 'kr-diagram-arrow-label', edge.label)]));
  const lines = svgNode('svg', {'aria-hidden': 'true'});
  const board = element('div', {class: 'kr-diagram-board'}, lines,
                        element('ul', {class: 'kr-diagram-nodes'}, ...boxes.values()), ...labels.values());
  const view = element('div', {
    class: 'kr-diagram', role: 'region', 'aria-label': title, tabindex: '0',
  }, board);
  // The arrows in words, for readers that don't see them.
  const words = element('ul', {class: 'kr-visually-hidden'}, ...edges.map(
      ({from, to, label}) => element(
          'li', {}, `${names.get(from)} \u2192 ${names.get(to)}${label ? `: ${label}` : ''}`)));

  function draw(down) {
    const sizes = new Map([...boxes].map(([id, box]) => {
      const {offsetWidth: width, offsetHeight: height} = box;
      return [id, down ? {main: height, cross: width} : {main: width, cross: height}];
    }));
    const result = layOut(nodes, edges, sizes, labels.size ? LABEL_GAP : LAYER_GAP);
    const width = Math.ceil(down ? result.breadth : result.depth);
    const height = Math.ceil(down ? result.depth : result.breadth);
    return {...result, down, width, height};
  }

  function show({places, arrows, down, width, height}) {
    const move = (node, {main, cross}) => {
      const [x, y] = down ? [cross, main] : [main, cross];
      node.style.translate = `calc(${x}px - 50%) calc(${y}px - 50%)`;
    };
    for (const [id, box] of boxes) move(box, places.get(id));
    lines.replaceChildren(...arrows.flatMap(({points}) => [
      svgNode('path', {d: curve(points, down)}),
      svgNode('path', {d: arrowHead(points.at(-1), points.at(-2), down), class: 'kr-diagram-head'}),
    ]));
    for (const {edge, points} of arrows) {
      const middle = Math.floor((points.length - 1) / 2);
      const [a, b] = [points[middle], points[middle + 1]];
      const label = labels.get(edge);
      if (label) move(label, {main: (a.main + b.main) / 2, cross: (a.cross + b.cross) / 2});
    }
    const room = view.clientWidth;
    const scale = Math.max(SMALLEST_SCALE, Math.min(1, Math.floor(room / width * 1000) / 1000));
    lines.setAttribute('viewBox', `0 0 ${width} ${height}`);
    board.style.width = `${width}px`;
    board.style.height = `${height}px`;
    board.style.zoom = scale;
  }

  function update() {
    if (!view.clientWidth) return;
    board.style.zoom = 1;
    const wanted = direction !== 'right';
    let result = draw(wanted);
    // Side by side needs more room than a narrow chat has.
    if (!wanted && result.width * SMALLEST_SCALE > view.clientWidth) result = draw(true);
    show(result);
  }
  let width = 0;
  new ResizeObserver(() => {
    if (view.clientWidth !== width) {
      width = view.clientWidth;
      update();
    }
  }).observe(view);
  document.fonts.ready.then(update);
  return [header(title), view, words];
}
