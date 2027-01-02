import lucide from './lib/lucide-static/nodes.mjs';

const svgNamespace = 'http://www.w3.org/2000/svg';

function svgNode(tag, attrs) {
  const element = document.createElementNS(svgNamespace, tag);
  for (const [name, value] of Object.entries(attrs)) {
    element.setAttribute(name, value);
  }
  return element;
}

function symbol(size, label, attrs) {
  const dimension = Number.isFinite(size) && size > 0 ? size : 24;
  const svg = svgNode('svg', {
    class: 'kr-icon', viewBox: '0 0 24 24', focusable: 'false',
    width: dimension, height: dimension, ...attrs,
  });
  if (dimension === size) svg.style.setProperty('--kr-icon-size', size + 'px');
  if (typeof label === 'string' && label.trim()) {
    svg.setAttribute('role', 'img');
    svg.setAttribute('aria-label', label);
  } else {
    svg.setAttribute('aria-hidden', 'true');
  }
  return svg;
}

export function icon(name, {size, label} = {}) {
  if (typeof name !== 'string' || !Object.hasOwn(lucide, name)) return null;
  const svg = symbol(size, label, {
    fill: 'none', stroke: 'currentColor', 'stroke-width': 2,
    'stroke-linecap': 'round', 'stroke-linejoin': 'round',
  });
  for (const [tag, attrs] of lucide[name]) svg.append(svgNode(tag, attrs));
  return svg;
}

export async function brand(slug, {size, label, color} = {}) {
  if (typeof slug !== 'string' || !/^[a-z0-9][a-z0-9_-]*$/.test(slug)) return null;
  const first = slug[0];
  const group = first <= '9' ? '0-9' : first;
  const {default: logos} = await import('./lib/simple-icons/' + group + '.mjs');
  if (!Object.hasOwn(logos, slug)) return null;
  const [hex, d] = logos[slug];
  const svg = symbol(size, label, {fill: color === 'brand' ? '#' + hex : 'currentColor'});
  svg.append(svgNode('path', {d}));
  return svg;
}
