// One message of the chat. An answer is its texts, its drawings and the work
// between them. The work folds away when the answer is there.

import {copyButton} from './copy_button.js';
import {arrange, button, duration, element} from './dom.js';
import {icon} from './icons.js';
import {MarkdownView} from './markdown.js';
import {cite, noCitations, sourceList} from './sources.js';
import type {SourceCitation, TranscriptItem} from './transcript.mojom-webui.js';
import {NoteView, PlanView, WorkView} from './work_log.js';
import {summarize} from './work_summary.js';

// A longer text before the last step is part of the answer, and not a remark
// about what comes next.
const REMARK_LENGTH = 280;

interface Drawing {
  offset: number;
  card: HTMLElement;
}

type Block = {kind: 'text', key: string, text: string, remark: boolean}|
    {kind: 'work', key: string, items: TranscriptItem[]}|
    {kind: 'plan'|'note', key: string, item: TranscriptItem}|
    {kind: 'drawing', key: string, card: HTMLElement};

export class MessageView {
  readonly root: HTMLElement;
  private readonly body = element('div', 'body');
  private readonly content = element('div', 'content');
  private readonly clock = element('span', 'clock');
  private readonly texts = new Map<string, MarkdownView>();
  private readonly works = new Map<string, WorkView>();
  private readonly plans = new Map<string, PlanView>();
  private readonly notes = new Map<string, NoteView>();
  private readonly drawings: Drawing[] = [];
  private items: TranscriptItem[] = [];
  private citations = noCitations;
  private finished = false;
  private folded = true;
  private worked = 0;
  private header: HTMLElement|null = null;
  private footer: HTMLElement|null = null;
  private sources: HTMLElement[] = [];

  constructor(private readonly id: string, private text: string) {
    const role = id.startsWith('user-') ? 'user' :
        id.startsWith('error-')         ? 'error' :
                                          'assistant';
    this.root = element('article', role);
    this.root.append(this.body);
    if (role === 'assistant') {
      this.root.setAttribute('aria-busy', 'true');
    }
  }

  get isAnswer(): boolean {
    return this.root.className === 'assistant';
  }

  setText(text: string) {
    this.text = text;
  }

  setItem(item: TranscriptItem) {
    const known = this.items.findIndex(({id}) => id === item.id);
    if (known < 0) {
      this.items.push(item);
    } else {
      this.items[known] = item;
    }
  }

  addDrawing(offset: number, card: HTMLElement) {
    this.drawings.push({offset, card});
  }

  setSources(sources: SourceCitation[]) {
    if (sources.length && !this.sources.length) {
      this.citations = cite(this.id, sources);
      this.sources = sourceList(this.id, sources);
      this.footer = null;
    }
  }

  // `worked` is zero where nobody noted the time, as in an older chat.
  finish(worked: number) {
    this.finished = true;
    this.worked = worked || this.workTime();
    this.folded = ![...this.works.values()].some(work => work.touched);
    this.root.removeAttribute('aria-busy');
  }

  // What the line above a running answer counts.
  setClock(time: string) {
    this.clock.textContent = time;
  }

  render() {
    if (!this.isAnswer) {
      this.renderPlain();
      return;
    }
    const blocks = this.blocks();
    const hidden = (block: Block) => block.kind === 'work' || block.kind === 'plan' ||
        (block.kind === 'text' && block.remark);
    const working = blocks.some(hidden);
    const shown = this.finished && this.folded ? blocks.filter(block => !hidden(block)) : blocks;
    const last = blocks[blocks.length - 1];
    arrange(this.content, shown.map(block => this.view(block, !this.finished && block === last)));
    this.header = this.finished ? this.fold(working) : this.progress(blocks);
    this.footer ??= this.finished && this.text.trim() ? this.tools() : null;
    arrange(this.body, [this.header, this.content, this.footer].filter(part => part !== null));
  }

  private renderPlain() {
    if (this.root.className === 'error') {
      this.body.replaceChildren(icon('info'), element('span', '', this.text));
      return;
    }
    this.body.replaceChildren(this.text);
    arrange(this.root, [this.body, copyButton('message-copy', 'Copy', () => this.text)]);
  }

  // From the first step to the end of the last one.
  private workTime(): number {
    const starts = this.items.map(item => item.started).filter(Boolean);
    const ends = this.items.map(item => item.ended);
    return starts.length ? Math.max(0, Math.max(...ends) - Math.min(...starts)) : 0;
  }

  private blocks(): Block[] {
    // A drawing comes after the steps that led to it.
    const parts = [
      ...this.items.map(item => ({offset: item.offset, item, drawing: null})),
      ...this.drawings.map(drawing => ({offset: drawing.offset, item: null, drawing})),
    ].sort((a, b) => a.offset - b.offset);
    const blocks: Block[] = [];
    let position = 0;
    const addText = (end: number) => {
      const text = this.text.slice(position, end);
      if (text.trim()) {
        blocks.push({kind: 'text', key: String(position), text, remark: false});
      }
      position = Math.max(position, end);
    };
    for (const {offset, item, drawing} of parts) {
      addText(Math.min(offset, this.text.length));
      const last = blocks[blocks.length - 1];
      if (drawing) {
        blocks.push({kind: 'drawing', key: '', card: drawing.card});
      } else if (item.kind === 'todo' || item.kind === 'plan') {
        blocks.push({kind: 'plan', key: item.id, item});
      } else if (item.kind === 'notice' || item.kind === 'error') {
        blocks.push({kind: 'note', key: item.id, item});
      } else if (last?.kind === 'work') {
        last.items.push(item);
      } else {
        blocks.push({kind: 'work', key: item.id, items: [item]});
      }
    }
    addText(this.text.length);
    const lastWork = blocks.findLastIndex(block => block.kind === 'work');
    const answer = blocks.findLast(block => block.kind === 'text');
    blocks.slice(0, Math.max(0, lastWork)).forEach(block => {
      if (block.kind === 'text') {
        block.remark = block !== answer && block.text.length <= REMARK_LENGTH;
      }
    });
    return blocks;
  }

  private view(block: Block, live: boolean): HTMLElement {
    switch (block.kind) {
      case 'text': {
        const view = known(this.texts, block.key, () => new MarkdownView());
        view.update(block.text, this.citations);
        return view.root;
      }
      case 'work': {
        const view = known(this.works, block.key, () => new WorkView(this.id));
        view.update(block.items, live);
        return view.root;
      }
      case 'plan': {
        const view = known(this.plans, block.key, () => new PlanView());
        view.update(block.item);
        return view.root;
      }
      case 'note': {
        const view = known(this.notes, block.key, () => new NoteView());
        view.update(block.item);
        return view.root;
      }
      case 'drawing':
        return block.card;
    }
  }

  // Counts the time above the steps. A plain answer shows by itself that it
  // goes on.
  private progress(blocks: Block[]): HTMLElement|null {
    if (blocks.length && blocks.every(block => block.kind === 'text')) {
      return null;
    }
    return this.header ?? progressLine(this.clock);
  }

  private fold(working: boolean): HTMLElement|null {
    if (!working) {
      return null;
    }
    const header = element('div', 'turn');
    const label = this.worked ? `Worked for ${duration(this.worked)}` : summarize(this.items).text;
    const toggle = button('turn-toggle', label);
    toggle.append(icon('chevron', 'chevron'));
    toggle.setAttribute('aria-expanded', String(!this.folded));
    toggle.addEventListener('click', () => {
      this.folded = !this.folded;
      this.render();
      this.body.querySelector<HTMLElement>('.turn-toggle')?.focus();
    });
    header.append(toggle);
    return header;
  }

  private tools(): HTMLElement {
    const footer = element('div', 'answer-tools');
    const words = () => this.text.replace(/ ?\[S[0-9]{1,3}\]/g, '').trim();
    footer.append(copyButton('', 'Copy', words), ...this.sources);
    return footer;
  }
}

// The line with the time of a running answer.
export function progressLine(clock: HTMLElement): HTMLElement {
  const line = element('div', 'turn');
  const label = element('span', 'turn-label');
  // Only the word is read out. The time changes every second.
  clock.setAttribute('aria-hidden', 'true');
  label.append('Working for', clock);
  line.append(label);
  return line;
}

function known<T>(views: Map<string, T>, key: string, make: () => T): T {
  let view = views.get(key);
  if (!view) {
    view = make();
    views.set(key, view);
  }
  return view;
}
