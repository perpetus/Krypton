// How the steps of an answer read, one by one and together.

import {duration} from './dom.js';
import type {IconName} from './icons.js';
import type {TranscriptItem} from './transcript.mojom-webui.js';

type Action = 'read'|'search'|'find'|'open'|'act'|'type'|'tabs'|'draw'|'ask'|
    'command'|'edit'|'files'|'agent'|'tool';

const browserActions: Readonly<Record<string, Action>> = {
  read_page: 'read',
  read_url: 'read',
  web_search: 'search',
  krypton_search_history: 'search',
  krypton_search_chats: 'search',
  find_on_page: 'find',
  open_url: 'open',
  krypton_open_tab: 'open',
  go_back: 'open',
  go_forward: 'open',
  reload_page: 'open',
  click: 'act',
  select_option: 'act',
  set_checked: 'act',
  scroll_page: 'act',
  scroll_to: 'act',
  act_batch: 'act',
  answer_dialog: 'act',
  press_key: 'type',
  type: 'type',
  current_tab: 'tabs',
  show: 'draw',
  html_render: 'draw',
  html_preview: 'draw',
  html_guide: 'draw',
  request_handoff: 'ask',
};

const actionIcons: Readonly<Record<Action, IconName>> = {
  read: 'read',
  search: 'search',
  find: 'find',
  open: 'open',
  act: 'click',
  type: 'type',
  tabs: 'tabs',
  draw: 'draw',
  ask: 'hand',
  command: 'command',
  edit: 'edit',
  files: 'find',
  agent: 'agent',
  tool: 'tool',
};

function actionOf(item: TranscriptItem): Action {
  switch (item.kind) {
    case 'web_search':
      return 'search';
    case 'command':
      return 'command';
    case 'file_change':
      return 'edit';
    case 'file_search':
      return 'files';
    case 'subagent':
      return 'agent';
    default:
      return browserActions[item.tool] ??
          (item.tool.startsWith('krypton_') ? 'tabs' : 'tool');
  }
}

export function isRunning(item: TranscriptItem): boolean {
  return item.status === 'running' || item.status === 'waiting' ||
      item.status === 'pending';
}

export function hasFailed(item: TranscriptItem): boolean {
  return item.status === 'failed' || item.status === 'declined';
}

// Zero while the step runs, or where nobody noted its times.
export function timeTaken(item: TranscriptItem): number {
  return item.started && item.ended > item.started ? item.ended - item.started : 0;
}

export function itemIcon(item: TranscriptItem): IconName {
  switch (item.kind) {
    case 'reasoning':
      return 'think';
    case 'approval':
      return 'approval';
    case 'todo':
    case 'plan':
      return 'plan';
    case 'notice':
    case 'error':
      return 'info';
    default:
      return actionIcons[actionOf(item)];
  }
}

export interface StepText {
  label: string;
  // What the step was about, such as a site or a search.
  detail: string;
  // `detail` is a command or a file.
  code?: boolean;
}

// What the browser sends for its own tools already reads like a sentence.
export function describe(item: TranscriptItem): StepText {
  const running = isRunning(item);
  const declined = item.status === 'declined';
  const detail = item.detail.split('\n')[0] ?? '';
  switch (item.kind) {
    case 'reasoning': {
      const taken = timeTaken(item);
      return {
        label: running ? 'Thinking' : taken ? `Thought for ${duration(taken)}` : 'Thought',
        detail: '',
      };
    }
    case 'command':
      return {label: declined ? 'Declined' : running ? 'Running' : 'Ran', detail, code: true};
    case 'file_change':
      return {label: running ? 'Editing' : 'Edited', detail, code: true};
    case 'file_search':
      return {label: running ? 'Searching' : 'Searched', detail, code: true};
    case 'web_search':
      return {label: running ? 'Searching the web' : 'Searched the web', detail};
    case 'subagent':
      return {label: running ? 'Running a helper' : 'Ran a helper', detail: item.title || detail};
    case 'approval': {
      const label = item.status === 'approved' ? 'Allowed' : declined ? 'Declined' : 'Asked to';
      return {label, detail: [item.title.toLowerCase(), detail].filter(Boolean).join(' ')};
    }
    default:
      return {label: item.title || item.text, detail};
  }
}

function times(count: number): string {
  return count === 1 ? '' : ` ${count} times`;
}

function things(count: number, one: string, many: string): string {
  return count === 1 ? one : `${count} ${many}`;
}

function clause(action: Action, items: readonly TranscriptItem[]): string {
  const count = items.length;
  switch (action) {
    case 'read': {
      // The same page again is still one page.
      const pages = new Set(items.map(item => item.detail || item.id)).size;
      return `read ${things(pages, 'a page', 'pages')}`;
    }
    case 'search':
      return `searched${items.every(item => item.tool.startsWith('krypton_')) ? '' : ' the web'}${times(count)}`;
    case 'find':
      return `searched in a page${times(count)}`;
    case 'open':
      return `opened ${things(count, 'a page', 'pages')}`;
    case 'act':
    case 'type':
      return `did ${things(count, 'one step', 'steps')} on the page`;
    case 'tabs':
      return 'worked with your tabs';
    case 'draw': {
      const drawn = items.filter(item => item.tool === 'show' || item.tool === 'html_render');
      return `made ${things(Math.max(1, drawn.length), 'a drawing', 'drawings')}`;
    }
    case 'ask':
      return 'asked you to take over';
    case 'command':
      return `ran ${things(count, 'a command', 'commands')}`;
    case 'edit':
      return `changed ${things(count, 'a file', 'files')}`;
    case 'files':
      return 'searched files';
    case 'agent':
      return `ran ${things(count, 'a helper', 'helpers')}`;
    case 'tool':
      return `used ${things(count, 'a tool', 'tools')}`;
  }
}

export interface Summary {
  text: string;
  icon: IconName;
  failed: number;
}

// One line for steps that are over, such as "Read 3 pages and searched the
// web". Thoughts and answered questions only count where nothing else happened.
export function summarize(items: readonly TranscriptItem[]): Summary {
  const steps = items.filter(
      item => item.kind !== 'reasoning' && item.kind !== 'approval');
  if (!steps.length) {
    const thoughts = items.filter(item => item.kind === 'reasoning');
    const taken = thoughts.reduce((sum, item) => sum + timeTaken(item), 0);
    return {
      text: !thoughts.length ? 'Asked you' : taken ? `Thought for ${duration(taken)}` : 'Thought',
      icon: thoughts.length ? 'think' : 'approval',
      failed: 0,
    };
  }
  const groups = new Map<Action, TranscriptItem[]>();
  for (const item of steps) {
    const action = actionOf(item);
    const group = action === 'type' ? 'act' : action;
    groups.set(group, [...(groups.get(group) ?? []), item]);
  }
  const shown = [...groups].slice(0, groups.size > 3 ? 2 : 3);
  const clauses = shown.map(([action, own]) => clause(action, own));
  const rest = steps.length - shown.reduce((sum, [, own]) => sum + own.length, 0);
  if (rest) {
    clauses.push(`did ${things(rest, 'one more step', 'more steps')}`);
  }
  const last = clauses.pop() ?? '';
  const text = clauses.length ? `${clauses.join(', ')} and ${last}` : last;
  const only = groups.size === 1 ? [...groups.keys()][0] : undefined;
  return {
    text: text.charAt(0).toUpperCase() + text.slice(1),
    icon: only ? actionIcons[only] : 'mixed',
    failed: steps.filter(hasFailed).length,
  };
}
