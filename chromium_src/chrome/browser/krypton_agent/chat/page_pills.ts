// The pages behind an answer or a step, as a row of pills.

import {connection} from './connection.js';
import {button, element} from './dom.js';
import type {SourceCitation} from './transcript.mojom-webui.js';

// More pages than these wait behind a button.
const SHOWN_PAGES = 5;

const iconUrls = new WeakMap<SourceCitation, string>();

export function sourceIcon(source: SourceCitation): HTMLElement {
  if (source.faviconPng.length) {
    let url = iconUrls.get(source);
    if (!url) {
      const png = new Blob([new Uint8Array(source.faviconPng)], {type: 'image/png'});
      url = URL.createObjectURL(png);
      iconUrls.set(source, url);
    }
    const image = element('img', 'source-icon');
    image.src = url;
    image.alt = '';
    return image;
  }
  const initial = element('span', 'source-icon source-initial',
                          source.site.charAt(0).toUpperCase());
  initial.setAttribute('aria-hidden', 'true');
  return initial;
}

// Every chat and every answer can have a source S1, so the message belongs to
// the address.
export function opensSource(
    target: HTMLElement, message: string, source: SourceCitation) {
  target.addEventListener('click', event => {
    if (event.isTrusted) {
      connection.openSource(`${message}/${source.id}`);
    }
  });
}

// The icons of the first sites, one on the other.
export function iconStack(pages: readonly SourceCitation[], most = 3): HTMLElement {
  const sites = new Map<string, SourceCitation>();
  for (const page of pages) {
    if (!sites.has(page.site)) {
      sites.set(page.site, page);
    }
  }
  const stack = element('span', 'source-stack');
  stack.setAttribute('aria-hidden', 'true');
  stack.append(...[...sites.values()].slice(0, most).map(sourceIcon));
  return stack;
}

// `numbers` has the number of a source that the answer names.
export class PagePills {
  readonly root = element('div', 'page-pills');
  private all = false;

  constructor(private readonly message: string) {
    this.root.addEventListener('keydown', event => this.move(event));
  }

  update(pages: readonly SourceCitation[], numbers?: ReadonlyMap<string, number>) {
    const few = this.all || pages.length <= SHOWN_PAGES + 1;
    const shown = few ? pages : pages.slice(0, SHOWN_PAGES);
    this.root.replaceChildren(...shown.map(page => this.pill(page, numbers?.get(page.id))));
    if (shown.length < pages.length) {
      const more = button('page-pill more', `+${pages.length - shown.length} more`);
      more.addEventListener('click', () => {
        this.all = true;
        this.update(pages, numbers);
        this.pills()[shown.length]?.focus();
      });
      this.root.append(more);
    }
  }

  private pill(page: SourceCitation, number?: number): HTMLButtonElement {
    const pill = button('page-pill');
    pill.title = page.displayUrl;
    pill.append(sourceIcon(page), element('bdi', 'page-title', page.title || page.site));
    if (number) {
      pill.prepend(element('span', 'page-number', String(number)));
    }
    opensSource(pill, this.message, page);
    return pill;
  }

  private pills(): HTMLElement[] {
    return [...this.root.querySelectorAll<HTMLElement>('.page-pill')];
  }

  // The arrow keys go from one page to the next.
  private move(event: KeyboardEvent) {
    const step = ['ArrowRight', 'ArrowDown'].includes(event.key) ? 1 :
        ['ArrowLeft', 'ArrowUp'].includes(event.key)             ? -1 :
                                                                   0;
    const pills = this.pills();
    const next = step && pills[pills.findIndex(pill => pill === document.activeElement) + step];
    if (next) {
      event.preventDefault();
      next.focus();
    }
  }
}
