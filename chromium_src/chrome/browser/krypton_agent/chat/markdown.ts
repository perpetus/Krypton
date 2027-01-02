// Turns a model's text into elements. No HTML is parsed, and nothing loads.

import {copyButton} from './copy_button.js';
import {element} from './dom.js';
import {noCitations, sourceChip} from './sources.js';
import type {Citations} from './sources.js';

// A paragraph, list or other block, with the lines it comes from.
interface Block {
  source: string;
  build: () => HTMLElement;
}

function safeUrl(value: string): URL|null {
  const url = URL.parse(value);
  const web = url?.protocol === 'https:' || url?.protocol === 'http:';
  return url && web && !url.username && !url.password ? url : null;
}

const inlinePattern = new RegExp(
    [
      '`([^`]+)`',                                          // 1 code
      '\\[(S[0-9]{1,3})\\]',                                // 2 citation
      '\\[([^\\]]{1,512})\\]\\((https?:\\/\\/[^)\\s]+)\\)',  // 3,4 link
      '\\*\\*([^*]+)\\*\\*|__([^_]+)__',                    // 5,6 bold
      '~~([^~]+)~~',                                        // 7 strike
      '\\*([^*\\s][^*]*)\\*|\\b_([^_\\s][^_]*)_\\b',        // 8,9 italic
      '(https?:\\/\\/[^\\s<>()]+[^\\s<>().,;:!?\'"])',      // 10 bare link
    ].join('|'),
    'g');

function inline(target: Node, text: string, citations: Citations) {
  const nested = (tag: 'strong'|'s'|'em', content: string) => {
    const node = element(tag);
    inline(node, content, citations);
    target.appendChild(node);
  };
  let offset = 0;
  for (const match of text.matchAll(inlinePattern)) {
    const start = match.index;
    target.appendChild(document.createTextNode(text.slice(offset, start)));
    if (match[1] !== undefined) {
      target.appendChild(element('code', '', match[1]));
    } else if (match[2] !== undefined) {
      const cited = citations.get(match[2]);
      if (cited) {
        target.appendChild(sourceChip(cited));
      }
    } else if (match[3] !== undefined || match[10] !== undefined) {
      const url = safeUrl(match[4] ?? match[10] ?? '');
      if (url) {
        const anchor = element('a', '', match[3] ?? url.href);
        anchor.href = url.href;
        anchor.rel = 'noreferrer';
        anchor.title = url.href;
        target.appendChild(anchor);
      } else {
        target.appendChild(document.createTextNode(match[0]));
      }
    } else if (match[5] !== undefined || match[6] !== undefined) {
      nested('strong', match[5] ?? match[6] ?? '');
    } else if (match[7] !== undefined) {
      nested('s', match[7]);
    } else {
      nested('em', match[8] ?? match[9] ?? '');
    }
    offset = start + match[0].length;
  }
  target.appendChild(document.createTextNode(text.slice(offset)));
}

function codeBlock(language: string, lines: string[]): HTMLElement {
  const block = element('div', 'code-block');
  const header = element('div', 'code-header');
  const code = element('code', '', lines.join('\n'));
  header.append(element('span', '', language || 'text'),
                copyButton('code-copy', 'Copy code', () => code.textContent ?? ''));
  const pre = element('pre');
  pre.append(code);
  block.append(header, pre);
  return block;
}

function tableCells(line: string): string[] {
  const row = line.trim().replace(/^\|/, '').replace(/\|$/, '');
  return row.split('|').map(cell => cell.trim());
}

function tableRow(tag: 'th'|'td', line: string, citations: Citations): HTMLElement {
  const row = element('tr');
  for (const text of tableCells(line)) {
    const cell = element(tag);
    inline(cell, text, citations);
    row.append(cell);
  }
  return row;
}

function table(lines: string[], citations: Citations): HTMLElement {
  const head = element('thead');
  head.append(tableRow('th', lines[0] ?? '', citations));
  const body = element('tbody');
  body.append(...lines.slice(2).map(line => tableRow('td', line, citations)));
  const grid = element('table');
  grid.append(head, body);
  const wrapper = element('div', 'table');
  wrapper.append(grid);
  return wrapper;
}

function paragraph(lines: string[], citations: Citations): HTMLElement {
  const block = element('p');
  lines.forEach((line, index) => {
    if (index) {
      block.append(element('br'));
    }
    inline(block, line, citations);
  });
  return block;
}

const fencePattern = /^\s*(```+|~~~+)\s*([\w+#.-]*)/;
const headingPattern = /^(#{1,6})\s+(.*)$/;
const rulePattern = /^\s*([-*_])(\s*\1){2,}\s*$/;
const quotePattern = /^\s*>/;
const itemPattern = /^(\s*)([-*+]|\d{1,9}[.)])\s+(.*)$/;
const continuedPattern = /^\s{2,}\S/;
const tableRulePattern = /^\s*\|?\s*:?-{2,}:?\s*(\|\s*:?-{2,}:?\s*)*\|?\s*$/;

function list(lines: string[], citations: Citations): HTMLElement {
  const first = itemPattern.exec(lines[0] ?? '');
  const indent = (first?.[1] ?? '').length;
  const ordered = /\d/.test(first?.[2] ?? '');
  const root = element(ordered ? 'ol' : 'ul');
  if (ordered) {
    root.setAttribute('start', String(parseInt(first?.[2] ?? '1', 10) || 1));
  }
  let item: {node: HTMLLIElement, text: string[], children: string[]}|null =
      null;
  const close = () => {
    if (!item) {
      return;
    }
    const task = /^\[([ xX~])\]\s+(.*)$/.exec(item.text[0] ?? '');
    if (task) {
      item.node.classList.add('task');
      item.node.dataset['state'] = task[1] === ' ' ? 'open' :
          task[1] === '~'                          ? 'running' :
                                                     'done';
      item.text[0] = task[2] ?? '';
    }
    inline(item.node, item.text.join(' '), citations);
    if (item.children.length) {
      item.node.append(list(item.children, citations));
    }
    root.append(item.node);
    item = null;
  };
  for (const line of lines) {
    const match = itemPattern.exec(line);
    if (match && (match[1] ?? '').length <= indent) {
      close();
      item = {node: element('li'), text: [match[3] ?? ''], children: []};
    } else if (item && match) {
      item.children.push(line);
    } else if (item && line.trim()) {
      if (item.children.length) {
        item.children.push(line);
      } else {
        item.text.push(line.trim());
      }
    }
  }
  close();
  return root;
}

function parse(text: string, citations: Citations): Block[] {
  const lines = text.split('\n');
  const blocks: Block[] = [];
  const at = (index: number) => lines[index] ?? '';
  const startsTable = (index: number) =>
      at(index).includes('|') && tableRulePattern.test(at(index + 1));
  const startsBlock = (index: number) => {
    const line = at(index);
    return !line.trim() || fencePattern.test(line) ||
        headingPattern.test(line) || rulePattern.test(line) ||
        quotePattern.test(line) || itemPattern.test(line) || startsTable(index);
  };
  let index = 0;
  while (index < lines.length) {
    const start = index;
    const line = at(index);
    const add = (build: (own: string[]) => HTMLElement) => {
      const own = lines.slice(start, index);
      blocks.push({source: own.join('\n'), build: () => build(own)});
    };
    const fence = fencePattern.exec(line);
    const heading = headingPattern.exec(line);
    if (!line.trim()) {
      ++index;
    } else if (fence) {
      const code: string[] = [];
      for (++index; index < lines.length; ++index) {
        if (at(index).trim().startsWith(fence[1] ?? '```')) {
          break;
        }
        code.push(at(index));
      }
      ++index;
      add(() => codeBlock(fence[2] ?? '', code));
    } else if (heading) {
      ++index;
      add(() => {
        const level = Math.min(6, (heading[1] ?? '#').length + 1);
        const block = element(`h${level}` as 'h2');
        inline(block, heading[2] ?? '', citations);
        return block;
      });
    } else if (rulePattern.test(line)) {
      ++index;
      add(() => element('hr'));
    } else if (quotePattern.test(line)) {
      while (index < lines.length && quotePattern.test(at(index))) {
        ++index;
      }
      add(own => {
        const quoted = own.map(row => row.replace(/^\s*>\s?/, '')).join('\n');
        const quote = element('blockquote');
        quote.append(...parse(quoted, citations).map(block => block.build()));
        return quote;
      });
    } else if (startsTable(index)) {
      index += 2;
      while (index < lines.length && at(index).includes('|')) {
        ++index;
      }
      add(own => table(own, citations));
    } else if (itemPattern.test(line)) {
      const belongs = (row: string) =>
          itemPattern.test(row) || continuedPattern.test(row);
      while (index < lines.length &&
             belongs(at(index).trim() ? at(index) : at(index + 1))) {
        ++index;
      }
      add(own => list(own, citations));
    } else {
      do {
        ++index;
      } while (index < lines.length && !startsBlock(index));
      add(own => paragraph(own, citations));
    }
  }
  return blocks;
}

// A text that grows while it is shown. Blocks whose lines stay the same keep
// their elements, and with them the user's selection.
export class MarkdownView {
  readonly root = element('div', 'markdown');
  private sources: string[] = [];
  private citations = noCitations;

  update(text: string, citations = noCitations) {
    const blocks = parse(text, citations);
    const known = citations === this.citations ? this.sources : [];
    blocks.forEach((block, index) => {
      if (known[index] === block.source) {
        return;
      }
      const shown = this.root.children[index];
      if (shown) {
        shown.replaceWith(block.build());
      } else {
        this.root.append(block.build());
      }
    });
    while (this.root.children.length > blocks.length) {
      this.root.lastElementChild?.remove();
    }
    this.sources = blocks.map(block => block.source);
    this.citations = citations;
  }
}
