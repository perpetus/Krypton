// What steps searched for, and the pages they found or read.

import {element} from './dom.js';
import {icon} from './icons.js';
import {PagePills} from './page_pills.js';
import type {SourceCitation, TranscriptItem} from './transcript.mojom-webui.js';

// Searches and readings of the web that worked. Their pages say what they did.
export function isLookup(item: TranscriptItem): boolean {
  return item.pages.length > 0 || (item.tool === 'web_search' && item.status === 'completed');
}

// Pages that were read have a source ID. Those that a search only found have
// the ID of a link.
function wasRead(page: SourceCitation): boolean {
  return page.id.startsWith('S');
}

// Every page once, and first those with an icon and a title of their own.
export function pagesOf(items: readonly TranscriptItem[]): SourceCitation[] {
  const pages = new Map<string, SourceCitation>();
  const all = items.flatMap(item => item.pages);
  for (const page of [...all.filter(wasRead), ...all.filter(page => !wasRead(page))]) {
    if (!pages.has(page.displayUrl)) {
      pages.set(page.displayUrl, page);
    }
  }
  return [...pages.values()];
}

// The searches in one line of words, and a pill for each page.
export class LookupView {
  readonly root = element('div', 'lookup');
  private readonly pills: PagePills;

  constructor(message: string) {
    this.pills = new PagePills(message);
  }

  update(items: readonly TranscriptItem[]) {
    const parts: HTMLElement[] = [];
    const searches = new Set(items.filter(item => item.tool === 'web_search')
                                 .map(item => item.detail)
                                 .filter(Boolean));
    if (searches.size) {
      const line = element('div', 'lookup-words');
      line.append(icon('search'), element('span', '', [...searches].join(' \u00b7 ')));
      parts.push(line);
    }
    const pages = pagesOf(items);
    if (pages.length) {
      this.pills.update(pages);
      parts.push(this.pills.root);
    }
    this.root.replaceChildren(...parts);
  }
}
