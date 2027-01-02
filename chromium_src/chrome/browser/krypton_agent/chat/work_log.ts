// The steps between the parts of an answer: one line while they run, one line
// that sums them up afterwards, and the whole list on a click.

import {button, arrange, duration, element} from './dom.js';
import {icon} from './icons.js';
import {MarkdownView} from './markdown.js';
import {iconStack} from './page_pills.js';
import type {TranscriptItem} from './transcript.mojom-webui.js';
import {isLookup, LookupView, pagesOf} from './work_pages.js';
import {describe, hasFailed, itemIcon, summarize, timeTaken} from './work_summary.js';
import type {StepText} from './work_summary.js';

function stepText({label, detail, code}: StepText): HTMLElement {
  const text = element('span', 'step-text', label);
  if (detail) {
    text.append(' ', element(code ? 'code' : 'span', 'step-detail', detail));
  }
  return text;
}

// A light runs over the text. Two moving layers let the compositor do it.
function withLight(text: HTMLElement): HTMLElement {
  const copy = text.cloneNode(true) as HTMLElement;
  const beam = element('span', 'beam');
  beam.setAttribute('aria-hidden', 'true');
  const back = element('span', 'beam-back');
  back.append(copy);
  beam.append(back);
  const lit = element('span', 'lit');
  lit.append(text, beam);
  return lit;
}

function iconCell(name: Parameters<typeof icon>[0]): HTMLElement {
  const cell = element('span', 'step-icon');
  cell.append(icon(name));
  return cell;
}

function failureMark(text: string): HTMLElement {
  const mark = element('span', 'step-failed');
  mark.title = text;
  mark.setAttribute('role', 'img');
  mark.setAttribute('aria-label', text);
  mark.append(icon('close'));
  return mark;
}

// The last paragraph of a thought that is still being written.
function lastThought(text: string): string {
  const paragraphs = text.split(/\n\s*\n/).filter(part => part.trim());
  const last = paragraphs[paragraphs.length - 1] ?? '';
  return last.replace(/^[#>\s*-]+|[*_`]/g, '').trim().slice(-600);
}

// A step of the open list. Its own text opens below it.
class StepRow {
  readonly root = element('div', 'step');
  private open = false;
  private body: HTMLElement|null = null;
  private thought: MarkdownView|null = null;
  private item: TranscriptItem|null = null;

  update(item: TranscriptItem) {
    if (item === this.item) {
      return;
    }
    this.item = item;
    this.render(item);
  }

  private render(item: TranscriptItem) {
    const text = this.contents(item);
    const line = text ? button('step-line') : element('div', 'step-line');
    line.append(iconCell(itemIcon(item)), stepText(describe(item)));
    if (hasFailed(item)) {
      line.append(failureMark(item.status === 'declined' ? 'Not allowed' : 'Failed'));
    }
    const taken = timeTaken(item);
    if (taken >= 1000 && item.kind !== 'reasoning') {
      line.append(element('span', 'step-time', duration(taken)));
    }
    if (text) {
      line.append(icon('chevron', 'chevron'));
      line.setAttribute('aria-expanded', String(this.open));
      line.addEventListener('click', () => {
        this.open = !this.open;
        this.render(item);
        this.root.querySelector<HTMLElement>('.step-line')?.focus();
      });
    }
    this.body = this.open && text ? this.fill(item, text) : null;
    arrange(this.root, this.body ? [line, this.body] : [line]);
  }

  private contents(item: TranscriptItem): string {
    return item.kind === 'reasoning' ? item.text : item.output || item.text;
  }

  private fill(item: TranscriptItem, text: string): HTMLElement {
    const body = this.body ?? element('div', 'step-body');
    if (item.kind === 'reasoning' || item.kind === 'subagent') {
      this.thought ??= new MarkdownView();
      this.thought.update(text);
      arrange(body, [this.thought.root]);
    } else {
      body.replaceChildren(element('pre', 'step-output', text));
    }
    return body;
  }
}

// Steps without text between them.
export class WorkView {
  readonly root = element('div', 'work');
  // The user looked into it, so it stays as it is.
  touched = false;
  private readonly rows = new Map<string, StepRow>();
  private readonly details = element('div', 'work-details');
  private readonly list = element('div', 'steps');
  private readonly count = element('div', 'work-count');
  private readonly lookup: LookupView;
  private head: HTMLElement|null = null;
  private open = false;
  private items: readonly TranscriptItem[] = [];
  private live = false;

  constructor(message: string) {
    this.lookup = new LookupView(message);
    // Each step would be read out otherwise, over the answer.
    this.root.setAttribute('aria-live', 'off');
    this.list.setAttribute('role', 'group');
    this.list.setAttribute('aria-label', 'Steps');
  }

  // `live` means that the answer still goes on behind the last step.
  update(items: readonly TranscriptItem[], live: boolean) {
    const same = live === this.live && items.length === this.items.length &&
        items.every((item, index) => item === this.items[index]);
    if (same) {
      return;
    }
    this.items = items;
    this.live = live;
    this.render();
  }

  private render() {
    const only = this.items.length === 1 && !this.live ? this.items[0] : undefined;
    if (only && !isLookup(only)) {
      // A list of one step says no more than the step itself.
      this.head = null;
      arrange(this.root, [this.row(only).root]);
      return;
    }
    const focused = this.head !== null && document.activeElement === this.head;
    this.head = this.live ? this.liveHead() : this.summaryHead();
    this.head.setAttribute('aria-expanded', String(this.open));
    this.head.addEventListener('click', () => {
      this.open = !this.open;
      this.touched = true;
      this.render();
    });
    this.root.classList.toggle('open', this.open);
    if (this.open) {
      this.fillDetails();
    }
    arrange(this.root, this.open ? [this.head, this.details] : [this.head]);
    if (focused) {
      this.head.focus();
    }
  }

  // First the searches and their pages, then the other steps.
  private fillDetails() {
    const lookups = this.items.filter(isLookup);
    const others = this.items.filter(item => !isLookup(item));
    this.lookup.update(lookups);
    arrange(this.list, others.map(item => this.row(item).root));
    const calls = this.items.filter(item => item.kind !== 'reasoning').length;
    this.count.textContent = calls === 1 ? '1 call' : `${calls} calls`;
    arrange(this.details, [
      ...(lookups.length ? [this.lookup.root] : []),
      ...(others.length ? [this.list] : []),
      ...(calls ? [this.count] : []),
    ]);
  }

  private row(item: TranscriptItem): StepRow {
    let row = this.rows.get(item.id);
    if (!row) {
      row = new StepRow();
      this.rows.set(item.id, row);
    }
    row.update(item);
    return row;
  }

  // The newest step, with the thought that led to it.
  private liveHead(): HTMLElement {
    const head = button('work-head');
    const newest = this.items[this.items.length - 1];
    const before = this.items[this.items.length - 2];
    const thought = newest?.kind === 'reasoning' ? newest : before;
    const words = !this.open && thought?.kind === 'reasoning' ? lastThought(thought.text) : '';
    if (words) {
      const line = element('span', 'step-line thought');
      line.append(iconCell('think'), element('span', 'thought-text', words));
      head.append(line);
    }
    if (newest && (newest !== thought || !words)) {
      const line = element('span', 'step-line');
      line.append(iconCell(itemIcon(newest)), withLight(stepText(describe(newest))));
      head.append(line);
    }
    return head;
  }

  private summaryHead(): HTMLElement {
    const {text, icon: name, failed} = summarize(this.items);
    const head = button('work-head');
    const line = element('span', 'step-line');
    const pages = pagesOf(this.items);
    line.append(pages.length ? iconStack(pages) : iconCell(name),
                element('span', 'step-text', text));
    if (failed) {
      line.append(failureMark(failed === 1 ? 'One step failed' : `${failed} steps failed`));
    }
    line.append(icon('chevron', 'chevron'));
    head.append(line);
    return head;
  }
}

// The provider's own list of what it is going to do.
export class PlanView {
  readonly root = element('div', 'plan');
  private readonly text = new MarkdownView();
  private readonly count = element('span', 'plan-count');

  constructor() {
    const head = element('div', 'plan-head');
    head.append(icon('plan'), 'Plan', this.count);
    this.root.append(head, this.text.root);
  }

  update(item: TranscriptItem) {
    const steps = item.text.split('\n').filter(step => step.trim());
    const listed = item.kind === 'todo';
    const done = steps.filter(step => /^\[[xX]\]/.test(step.trim())).length;
    this.count.textContent = listed ? `${done} of ${steps.length}` : '';
    this.text.update(listed ? steps.map(step => `- ${step}`).join('\n') : item.text);
  }
}

// What the user should know about the answer, in the sender's words.
export class NoteView {
  readonly root = element('div', 'note');

  update(item: TranscriptItem) {
    this.root.classList.toggle('failed', item.kind === 'error');
    this.root.replaceChildren(
        icon('info'), element('span', '', item.text || item.title));
  }
}
