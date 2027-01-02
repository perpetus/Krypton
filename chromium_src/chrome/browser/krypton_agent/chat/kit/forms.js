import {button, element, header, icon, picture, pictureCredit, prose,
        sourceButton} from './form_parts.js';
import {diagram} from './form_diagram.js';
import {quiz, studyCards} from './form_practice.js';

function figure({image, alt, caption, ...item}) {
  return element('figure', {}, picture(image, alt),
                 element('figcaption', {}, prose('p', '', caption), pictureCredit(item)));
}

function gallery({title, items}) {
  if (items.length === 1) return [header(title), figure(items[0])];
  const status = element('output', {class: 'kr-muted kr-number', 'aria-live': 'polite'});
  const stage = element('div', {class: 'kr-gallery-stage'});
  let current = 0;
  const thumbnails = items.map((item, index) => {
    const control = button('', () => show(index), {className: 'kr-gallery-thumbnail'});
    control.setAttribute('aria-label', item.alt);
    control.append(item.image ? picture(item.image) : icon('picture'));
    return control;
  });
  function show(index) {
    current = (index + items.length) % items.length;
    stage.replaceChildren(figure(items[current]));
    status.value = `${current + 1} / ${items.length}`;
    thumbnails.forEach((control, place) => {
      control.setAttribute('aria-pressed', String(place === current));
    });
  }
  const strip = element('div', {class: 'kr-gallery-strip', role: 'group', 'aria-label': title},
                        ...thumbnails);
  strip.addEventListener('keydown', event => {
    if (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight') return;
    event.preventDefault();
    const direction = getComputedStyle(strip).direction === 'rtl' ? -1 : 1;
    show(current + (event.key === 'ArrowRight' ? direction : -direction));
    thumbnails[current].focus();
  });
  show(0);
  return [header(title, status), element('div', {class: 'kr-form-screen'}, stage, strip),
          element('div', {class: 'kr-form-print'}, ...items.map(figure))];
}

function pagePreviews({title, pages}) {
  return [header(title), element('ul', {class: 'kr-previews'}, ...pages.map(page => {
    const name = page.title || page.site || page.source;
    const open = sourceButton(page.source, name, 'kr-preview-open');
    return element(
        'li', {},
        page.image ? picture(page.image) :
            element('div', {class: 'kr-form-picture kr-preview-initial', 'aria-hidden': 'true'},
                    (page.site || name).charAt(0).toUpperCase()),
        element('div', {class: 'kr-preview-body'}, element('h3', {dir: 'auto'}, open),
                page.site && page.site !== name ? prose('span', 'kr-muted', page.site) : null,
                prose('p', '', page.description)));
  }))];
}

// Only charts need the chart library.
async function chart(data) {
  const {chartForm} = await import('./form_chart.js');
  return chartForm(data);
}

const forms = {
  chart, diagram, gallery, page_previews: pagePreviews, quiz, study_cards: studyCards,
};

const source = document.getElementById('krypton-form');
if (source) {
  const {kind, data} = JSON.parse(source.textContent);
  if (Object.hasOwn(forms, kind)) {
    document.title = data.title;
    document.body.append(element('main', {class: `kr-render kr-form kr-form-${kind}`},
                                 ...await forms[kind](data)));
  }
}
