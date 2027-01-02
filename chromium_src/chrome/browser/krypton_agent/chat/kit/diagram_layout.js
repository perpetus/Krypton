// Places the boxes of a diagram in layers, so that its arrows point one way
// and cross as little as possible. Everything is measured along the direction
// of the arrows ("main") and across it ("cross").

const GAP = 28;
const SWEEPS = 8;

// Each box's layer: one after the last box that points to it. An arrow that
// would close a circle counts the other way around.
function rank(nodes, edges) {
  const leaving = new Map(nodes.map(node => [node.id, []]));
  const arriving = new Set();
  for (const edge of edges) {
    if (edge.from === edge.to) continue;
    leaving.get(edge.from).push(edge);
    arriving.add(edge.to);
  }
  const state = new Map();
  const order = [];
  const links = [];
  const visit = id => {
    state.set(id, 'open');
    for (const edge of leaving.get(id)) {
      const back = state.get(edge.to) === 'open';
      links.push(back ? {edge, from: edge.to, to: edge.from, back} : {edge, from: edge.from, to: edge.to, back});
      if (!state.has(edge.to)) visit(edge.to);
    }
    state.set(id, 'done');
    order.unshift(id);
  };
  const starts = nodes.filter(node => !arriving.has(node.id));
  for (const {id} of [...starts, ...nodes]) {
    if (!state.has(id)) visit(id);
  }
  const ranks = new Map(nodes.map(node => [node.id, 0]));
  for (const id of order) {
    for (const link of links) {
      if (link.from === id) ranks.set(link.to, Math.max(ranks.get(link.to), ranks.get(id) + 1));
    }
  }
  // A box that only points on stands right before what it points to.
  for (const id of order) {
    const next = links.filter(link => link.from === id).map(link => ranks.get(link.to));
    if (next.length && !links.some(link => link.to === id)) ranks.set(id, Math.min(...next) - 1);
  }
  return {ranks, links};
}

const mean = (numbers, otherwise) => numbers.length ?
    numbers.reduce((sum, number) => sum + number, 0) / numbers.length : otherwise;

// Moves the boxes of a layer towards where their neighbors are, and keeps
// their order and the gaps between them.
function settle(layer, wanted) {
  const apart = (a, b) => (a.cross + b.cross) / 2 + (a.node && b.node ? GAP : GAP / 2);
  const low = [];
  const high = [];
  layer.forEach((box, index) => {
    low[index] = index ? Math.max(wanted[index], low[index - 1] + apart(layer[index - 1], box)) : wanted[index];
  });
  for (let index = layer.length - 1; index >= 0; --index) {
    const next = layer[index + 1];
    high[index] = next ? Math.min(wanted[index], high[index + 1] - apart(layer[index], next)) : wanted[index];
  }
  layer.forEach((box, index) => {
    box.at = (low[index] + high[index]) / 2;
  });
}

// `sizes` has the main and cross size of each box by its ID. Returns the middle
// of every box, the points that every arrow passes, and the size of it all.
export function layOut(nodes, edges, sizes, layerGap) {
  const {ranks, links} = rank(nodes, edges);
  const layers = Array.from({length: Math.max(...ranks.values()) + 1}, () => []);
  const boxes = new Map();
  for (const {id} of nodes) {
    const box = {node: id, ...sizes.get(id), before: [], after: []};
    boxes.set(id, box);
    layers[ranks.get(id)].push(box);
  }
  // An arrow past other layers keeps a lane free in each of them.
  const routes = links.map(link => {
    const passed = [boxes.get(link.from)];
    for (let layer = ranks.get(link.from) + 1; layer < ranks.get(link.to); ++layer) {
      const lane = {node: null, main: 0, cross: 8, before: [], after: []};
      layers[layer].push(lane);
      passed.push(lane);
    }
    passed.push(boxes.get(link.to));
    passed.slice(1).forEach((box, index) => {
      passed[index].after.push(box);
      box.before.push(passed[index]);
    });
    return {...link, passed};
  });

  const place = layer => layer.forEach((box, index) => {
    box.order = index;
  });
  layers.forEach(place);
  for (let sweep = 0; sweep < SWEEPS; ++sweep) {
    const down = sweep % 2 === 0;
    for (const layer of down ? layers : layers.toReversed()) {
      const keys = new Map(layer.map(box => [
        box, mean((down ? box.before : box.after).map(other => other.order), box.order),
      ]));
      layer.sort((a, b) => keys.get(a) - keys.get(b));
      place(layer);
    }
  }
  for (const layer of layers) settle(layer, layer.map(() => 0));
  for (let sweep = 0; sweep < SWEEPS; ++sweep) {
    const down = sweep % 2 === 0;
    for (const layer of down ? layers : layers.toReversed()) {
      settle(layer, layer.map(box => mean((down ? box.before : box.after).map(other => other.at), box.at)));
    }
  }

  const all = layers.flat();
  const start = Math.min(...all.map(box => box.at - box.cross / 2));
  const breadth = Math.max(...all.map(box => box.at + box.cross / 2)) - start;
  let depth = 0;
  for (const layer of layers) {
    const thickness = Math.max(...layer.map(box => box.main));
    for (const box of layer) {
      box.at -= start;
      box.middle = depth + thickness / 2;
    }
    depth += thickness + layerGap;
  }

  // Arrows leave and reach a box side by side, in the order of their ends.
  const port = (box, side, route) => {
    const own = routes.filter(({passed}) => (side === 'after' ? passed[0] : passed.at(-1)) === box);
    const end = ({passed}) => (side === 'after' ? passed[1] : passed.at(-2)).at;
    own.sort((a, b) => end(a) - end(b));
    return box.at + box.cross * ((own.indexOf(route) + 1) / (own.length + 1) - .5);
  };
  const arrows = routes.map(route => {
    const {passed, edge, back} = route;
    const from = passed[0];
    const to = passed.at(-1);
    const points = [
      {main: from.middle + from.main / 2, cross: port(from, 'after', route)},
      ...passed.slice(1, -1).map(lane => ({main: lane.middle, cross: lane.at})),
      {main: to.middle - to.main / 2, cross: port(to, 'before', route)},
    ];
    return {edge, points: back ? points.reverse() : points};
  });
  return {
    places: new Map([...boxes].map(([id, box]) => [id, {main: box.middle, cross: box.at}])),
    arrows,
    depth: depth - layerGap,
    breadth,
  };
}
