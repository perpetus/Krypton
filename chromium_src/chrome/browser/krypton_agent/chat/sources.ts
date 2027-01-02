// The pages that an answer is based on.

import {button, element} from './dom.js';
import {icon} from './icons.js';
import {iconStack, opensSource, PagePills, sourceIcon} from './page_pills.js';
import type {SourceCitation} from './transcript.mojom-webui.js';

// A source that the answer's text names, by the ID in its citation.
export interface Cited {
  message: string;
  source: SourceCitation;
  number: number;
}

export type Citations = ReadonlyMap<string, Cited>;

export const noCitations: Citations = new Map();

export function cite(message: string, sources: readonly SourceCitation[]): Citations {
  const cited = sources.filter(source => source.cited);
  return new Map(cited.map(
      (source, index) => [source.id, {message, source, number: index + 1}]));
}

// The mark after a sentence that a source backs.
export function sourceChip({message, source, number}: Cited): HTMLButtonElement {
  const chip = button('source-chip');
  chip.title = source.title || source.site;
  chip.setAttribute('aria-label', `Source ${number}: ${source.site}`);
  chip.append(sourceIcon(source), String(number));
  opensSource(chip, message, source);
  return chip;
}

// The button that says how many pages were used, and the pages it opens.
export function sourceList(
    message: string, sources: readonly SourceCitation[]): HTMLElement[] {
  const toggle = button('sources-toggle');
  toggle.append(iconStack(sources, 4),
                sources.length === 1 ? '1 source' : `${sources.length} sources`,
                icon('chevron', 'chevron'));
  const numbers = new Map(
      [...cite(message, sources)].map(([id, {number}]) => [id, number]));
  const pills = new PagePills(message);
  pills.update([...sources.filter(source => source.cited),
                ...sources.filter(source => !source.cited)], numbers);
  const list = element('div', 'sources');
  list.append(pills.root);
  list.hidden = true;
  toggle.setAttribute('aria-expanded', 'false');
  toggle.addEventListener('click', () => {
    list.hidden = !list.hidden;
    toggle.setAttribute('aria-expanded', String(!list.hidden));
    // Below the last answer they would open out of sight.
    if (!list.hidden) {
      list.scrollIntoView({block: 'nearest', behavior: 'smooth'});
    }
  });
  return [toggle, list];
}
