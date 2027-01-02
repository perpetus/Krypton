import './ui.js';

export const text = {
  again: 'Again',
  answer: 'Answer',
  correct: 'Correct',
  done: 'Done',
  gotIt: 'Got it',
  next: 'Next',
  nextCard: 'Next card',
  nextQuestion: 'Next question',
  notQuite: 'Not quite',
  pictureMissing: 'The picture couldn\u2019t be loaded.',
  previousCard: 'Previous card',
  practiceMissed: count => count === 1 ?
      'Practice the one you missed' : `Practice the ${count} you missed`,
  practiceRepeated: count => count === 1 ?
      'Practice the one you repeated' : `Practice the ${count} you repeated`,
  results: 'See your result',
  showAnswer: 'Show answer',
  startOver: 'Start over',
  studied: count => count === 1 ? 'Card learned' : `All ${count} cards learned`,
};

const paths = {
  check: 'M4.5 12.5l5 5L19.5 7',
  cross: 'M6.5 6.5l11 11M17.5 6.5l-11 11',
  next: 'M9 5l7 7-7 7',
  open: 'M14 4h6v6M20 4l-9 9M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5',
  picture: 'M5 5h14a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1z' +
      'M4 16.5l5-5 4 4 2.5-2.5 4.5 4.5',
  previous: 'M15 5l-7 7 7 7',
};

// Model text only ever becomes text nodes; attributes come from the kit.
export function element(tag, attributes = {}, ...children) {
  const node = document.createElement(tag);
  for (const [name, value] of Object.entries(attributes)) {
    if (value === undefined || value === false) continue;
    node.setAttribute(name, value === true ? '' : value);
  }
  node.append(...children.filter(child => child !== null && child !== undefined));
  return node;
}

export function prose(tag, className, value) {
  return value ? element(tag, {class: className, dir: 'auto'}, value) : null;
}

export function icon(name) {
  const svgNamespace = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(svgNamespace, 'svg');
  svg.setAttribute('class', `kr-icon kr-form-icon-${name}`);
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  const path = document.createElementNS(svgNamespace, 'path');
  path.setAttribute('d', paths[name]);
  svg.append(path);
  return svg;
}

export function button(label, onClick, {className, iconName, iconOnly} = {}) {
  const control = element('button', {
    type: 'button',
    class: className,
    'aria-label': iconOnly && label,
    title: iconOnly && label,
  }, iconName ? icon(iconName) : null, iconOnly ? null : label);
  control.addEventListener('click', onClick);
  return control;
}

function openSource(sourceId, event) {
  if (event.isTrusted && window.parent !== window) {
    window.parent.postMessage({type: 'krypton-form-source', sourceId}, '*');
  }
}

export function sourceButton(sourceId, label, className = 'kr-form-source') {
  if (!sourceId) return null;
  const control = element('button', {type: 'button', class: className},
                          element('bdi', {}, label || sourceId), icon('open'));
  control.addEventListener('click', event => openSource(sourceId, event));
  return control;
}

function missingPicture(description) {
  return element('div', {class: 'kr-form-picture kr-form-picture-missing'},
                 icon('picture'),
                 element('span', {dir: 'auto'}, description || text.pictureMissing));
}

export function picture(source, description = '') {
  if (!source?.startsWith('data:image/')) return missingPicture(description);
  const image = element('img', {class: 'kr-form-picture', src: source, alt: description});
  image.addEventListener('error', () => image.replaceWith(missingPicture(description)),
                         {once: true});
  return image;
}

// The credit is left out when the item already names the same source.
export function pictureCredit(item) {
  return item.imageSource && item.imageSource !== item.source ?
      sourceButton(item.imageSource, item.imageSite) : null;
}

export function header(title, status) {
  return element('header', {class: 'kr-form-header'},
                 element('h2', {dir: 'auto'}, title), status);
}

export function progressBar() {
  return element('div', {class: 'kr-form-progress', 'aria-hidden': 'true'});
}

// One entry per part: 'done', 'right', 'wrong' or nothing yet.
export function showProgress(bar, parts) {
  bar.replaceChildren(...parts.map(part => element('span', {
    class: part && `kr-form-progress-${part}`,
  })));
}

// Sends short results to screen readers without moving the keyboard focus.
export function announcer() {
  return element('output', {class: 'kr-visually-hidden', 'aria-live': 'polite'});
}

export function hasModifier(event) {
  return event.ctrlKey || event.altKey || event.metaKey || event.shiftKey;
}
