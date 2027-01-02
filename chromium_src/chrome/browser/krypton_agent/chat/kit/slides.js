// Turns <main class="deck"> with a <section> for each slide into a viewer: the
// slide and a strip of all slides in a chat, a rail beside the slide in a tab,
// and the slide alone when it's presented. See the guide `slides`.

import './studio.js';
import {icon} from './icons.js';

const root = document.documentElement;
const deck = document.querySelector('main.deck');
const slides = deck ? [...deck.querySelectorAll(':scope > section')] : [];
const embedded = window.parent !== window;
const STILL_TIME = 2000;

const make = (tag, className, ...children) => {
  const node = document.createElement(tag);
  if (className) node.className = className;
  node.append(...children);
  return node;
};

function button(name, label, act, ...children) {
  const node = make('button', 'kr-button', ...(name ? [icon(name)] : []), ...children);
  node.type = 'button';
  node.title = label;
  node.setAttribute('aria-label', label);
  node.addEventListener('click', act);
  return node;
}

// What a slide drew on a canvas isn't part of its copy.
function copyOf(slide) {
  const copy = slide.cloneNode(true);
  copy.querySelectorAll('[id]').forEach(node => node.removeAttribute('id'));
  copy.removeAttribute('data-current');
  copy.setAttribute('data-in', '');
  const drawn = [...slide.querySelectorAll('canvas')];
  copy.querySelectorAll('canvas').forEach((canvas, index) => {
    if (drawn[index].width) canvas.getContext('2d')?.drawImage(drawn[index], 0, 0);
  });
  return copy;
}

class Viewer {
  current = 0;
  view = root.hasAttribute('data-capture') ? 'sheet' : embedded ? 'chat' : 'page';

  constructor() {
    const title = document.title.trim();
    slides.forEach((slide, index) => {
      slide.setAttribute('aria-roledescription', 'slide');
      slide.setAttribute('aria-label', `${index + 1} of ${slides.length}`);
      if (!slide.matches('.cover, .full, .plain')) {
        const foot = make('div', 'kr-foot', make('span', '', title),
                          make('span', '', `${index + 1} / ${slides.length}`));
        foot.setAttribute('aria-hidden', 'true');
        slide.append(foot);
      }
    });
    this.count = make('output', 'kr-count');
    this.back = button('arrow-left', 'Previous slide', () => this.show(this.current - 1));
    this.next = button('arrow-right', 'Next slide', () => this.show(this.current + 1));
    this.grid = button('layout-grid', 'All slides', () => this.overview());
    this.start = button('play', 'Present', () => this.present(), 'Present', make('kbd', '', 'P'));
    this.start.classList.add('kr-present');
    this.pages = slides.map((slide, index) => {
      const screen = make('span', 'kr-screen kr-thumb');
      const page = make('button', 'kr-page', make('span', 'kr-number', String(index + 1)), screen);
      page.type = 'button';
      page.setAttribute('aria-label', `Slide ${index + 1}: ${
          slide.querySelector('h1, h2, h3')?.textContent.trim() ?? ''}`);
      page.addEventListener('click', () => {
        this.overview(false);
        this.show(index);
      });
      return page;
    });
    const list = make('ol', 'kr-pages', ...this.pages.map(page => make('li', '', page)));
    this.main = make('div', 'kr-screen kr-main');
    this.root = make('div', 'kr-viewer');
    deck.before(this.root);
    this.main.append(deck);
    const bar = make('nav', 'kr-bar', this.back, this.next, this.count, this.grid);
    bar.setAttribute('aria-label', 'Slides');
    if (this.view === 'chat') {
      bar.append(this.start);
      this.root.append(this.main, bar, make('div', 'kr-rail', list));
    } else {
      this.root.append(make('div', 'kr-rail', list, this.start, bar), this.main);
    }
    this.setView(this.view);
    this.show(0);
    document.addEventListener('keydown', event => this.onKey(event));
    document.addEventListener('fullscreenchange', () => {
      if (!document.fullscreenElement && this.view === 'show') this.setView('page');
    });
    this.main.addEventListener('click', event => {
      if (this.view === 'show' && !event.target.closest('a, button, input, select, summary')) {
        this.show(this.current + 1);
      }
    });
    this.root.addEventListener('pointermove', () => this.wake());
    this.drawPages();
    // Charts and typefaces arrive after the first look.
    addEventListener('load', () => setTimeout(() => this.drawPages(), 400));
  }

  drawPages() {
    this.pages.forEach((page, index) => {
      const shell = deck.cloneNode(false);
      shell.removeAttribute('id');
      shell.inert = true;
      shell.setAttribute('aria-hidden', 'true');
      shell.append(copyOf(slides[index]));
      page.lastElementChild.replaceChildren(shell);
    });
  }

  setView(view) {
    this.view = view;
    this.root.dataset.view = view;
    this.wake();
  }

  show(index) {
    this.current = Math.max(0, Math.min(slides.length - 1, index));
    slides.forEach((slide, at) => {
      slide.toggleAttribute('data-current', at === this.current);
      if (at === this.current && !embedded) slide.setAttribute('data-in', '');
    });
    this.pages.forEach((page, at) => {
      if (at === this.current) page.setAttribute('aria-current', 'true');
      else page.removeAttribute('aria-current');
    });
    // Only the strip or the rail moves, never the chat around it.
    const page = this.pages[this.current].parentElement, list = page.parentElement;
    list.scrollTo({
      left: page.offsetLeft - (list.clientWidth - page.clientWidth) / 2,
      top: page.offsetTop - (list.clientHeight - page.clientHeight) / 2,
      behavior: 'smooth',
    });
    this.count.value = `${this.current + 1} of ${slides.length}`;
    this.back.disabled = this.current === 0;
    this.next.disabled = this.current === slides.length - 1;
  }

  overview(open = !this.root.hasAttribute('data-overview')) {
    this.root.toggleAttribute('data-overview', open);
    this.grid.setAttribute('aria-pressed', String(open));
  }

  present() {
    if (embedded) {
      // A frame can't fill the screen. The chat opens the deck in a tab.
      parent.postMessage({type: 'krypton-open'}, '*');
      return;
    }
    this.overview(false);
    this.setView('show');
    root.requestFullscreen?.().catch(() => {});
  }

  // The pointer goes while nobody moves it.
  wake() {
    this.root.removeAttribute('data-still');
    clearTimeout(this.still);
    if (this.view === 'show') {
      this.still = setTimeout(() => this.root.setAttribute('data-still', ''), STILL_TIME);
    }
  }

  onKey(event) {
    if (event.ctrlKey || event.metaKey || event.altKey ||
        event.target.closest?.('input, textarea, select, [contenteditable]')) {
      return;
    }
    const onButton = event.target.closest?.('button, a, summary');
    const act = {
      ArrowRight: () => this.show(this.current + 1),
      ArrowDown: () => this.show(this.current + 1),
      PageDown: () => this.show(this.current + 1),
      ArrowLeft: () => this.show(this.current - 1),
      ArrowUp: () => this.show(this.current - 1),
      PageUp: () => this.show(this.current - 1),
      Home: () => this.show(0),
      End: () => this.show(slides.length - 1),
      ' ': onButton ? undefined : () => this.show(this.current + 1),
      p: () => this.present(),
      g: () => this.overview(),
      Escape: () => this.view === 'show' ? this.setView('page') : this.overview(false),
    }[event.key.length === 1 ? event.key.toLowerCase() : event.key];
    if (act) {
      event.preventDefault();
      act();
    }
  }
}

if (slides.length) {
  const calm = matchMedia('(prefers-reduced-motion: reduce)').matches;
  // studio.js moves only what stands in a chat. A deck also moves on stage.
  root.toggleAttribute('data-moves', !calm && !root.hasAttribute('data-capture'));
  new Viewer();
}
