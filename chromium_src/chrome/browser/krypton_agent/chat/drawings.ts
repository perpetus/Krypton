// The frames that show an answer's cards and drawings. Each one is a page of
// its own that can only send the messages below.

import {connection} from './connection.js';
import {button, element} from './dom.js';
import {icon} from './icons.js';

const MINIMUM_HEIGHT = 80;
const MAXIMUM_HEIGHT = 2000;
const LONGEST_PROMPT = 120000;

interface Frame {
  id: string;
  title: string;
  frame: HTMLIFrameElement;
  visible: boolean;
  // Says the title where it isn't seen: the drawing has a headline of its own.
  name: (title: string) => void;
}

function isDrawing(id: string): boolean {
  return /^[0-9a-f]{32}$/i.test(id);
}

export class Drawings {
  private readonly frames = new Map<string, Frame>();
  private readonly heights = new Map<HTMLIFrameElement, number>();
  private readonly seen: IntersectionObserver;
  private dark = false;

  // `resize` runs its argument where the page can grow without jumping.
  constructor(private readonly resize: (grow: () => void) => void) {
    this.seen = new IntersectionObserver(entries => {
      for (const {target, isIntersecting} of entries) {
        const drawing = [...this.frames.values()].find(({frame}) => frame === target);
        if (drawing && drawing.visible !== isIntersecting) {
          drawing.visible = isIntersecting;
          this.sendVisibility(drawing);
        }
      }
    });
    document.addEventListener('visibilitychange', () => {
      this.frames.forEach(drawing => this.sendVisibility(drawing));
    });
    window.addEventListener('message', event => this.onMessage(event));
  }

  // A card with the drawing `id`, unless the page has it already.
  add(id: string, title: string, height: number): HTMLElement|null {
    if (!isDrawing(id) || this.frames.has(id)) {
      return null;
    }
    const frame = element('iframe');
    frame.setAttribute('sandbox', 'allow-scripts');
    frame.setAttribute('allow', 'fullscreen \'none\'');
    frame.referrerPolicy = 'no-referrer';
    const open = button('drawing-open');
    open.append(icon('open'));
    open.title = 'Open in a tab';
    const drawing: Frame = {
      id,
      title,
      frame,
      visible: false,
      name: text => {
        frame.title = text;
        open.setAttribute('aria-label', `Open ${text} in a tab`);
      },
    };
    open.addEventListener('click', event => {
      if (event.isTrusted) {
        connection.openRender(drawing.id);
      }
    });
    frame.addEventListener('load', () => {
      this.sendTheme(drawing);
      this.sendVisibility(drawing);
    });
    this.load(drawing, height);
    this.seen.observe(frame);

    const card = element('section', 'drawing');
    card.append(frame, open);
    return card;
  }

  // Shows the drawing `id` where `old` is.
  replace(old: string, id: string, title: string, height: number) {
    const drawing = this.frames.get(old);
    if (drawing && isDrawing(id)) {
      this.frames.delete(old);
      drawing.id = id;
      drawing.title = title;
      this.load(drawing, height);
    }
  }

  private load(drawing: Frame, height: number) {
    this.frames.set(drawing.id, drawing);
    drawing.name(drawing.title);
    drawing.frame.height = String(height);
    drawing.frame.src = `chrome-untrusted://krypton-agent-render/${drawing.id}`;
  }

  setDark(dark: boolean) {
    this.dark = dark;
    this.frames.forEach(drawing => this.sendTheme(drawing));
  }

  private sendTheme({frame}: Frame) {
    frame.contentWindow?.postMessage({type: 'krypton-theme', dark: this.dark}, '*');
  }

  private sendVisibility({frame, visible}: Frame) {
    frame.contentWindow?.postMessage(
        {type: 'krypton-render-visible', visible: visible && !document.hidden}, '*');
  }

  private onMessage({source, origin, data}: MessageEvent) {
    const drawing = source && origin === 'null' && data && typeof data === 'object' ?
        [...this.frames.values()].find(({frame}) => frame.contentWindow === source) :
        undefined;
    if (!drawing) {
      return;
    }
    const {id, frame, visible} = drawing;
    const clicked = visible && navigator.userActivation.isActive;
    if (data.type === 'krypton-render-size' && Number.isFinite(data.height)) {
      this.setHeight(frame, data.height);
    } else if (data.type === 'krypton-form-source' && clicked &&
               typeof data.sourceId === 'string' &&
               /^S[1-9][0-9]{0,3}$/.test(data.sourceId)) {
      connection.openSource(`${id}/${data.sourceId}`);
    } else if (data.type === 'krypton-open' && clicked) {
      connection.openRender(id);
    } else if (data.type === 'krypton-suggest' && clicked &&
               typeof data.text === 'string' && data.text.length > 0 &&
               data.text.length <= LONGEST_PROMPT) {
      connection.suggestPrompt(id, data.text);
    }
  }

  private setHeight(frame: HTMLIFrameElement, height: number) {
    const waiting = this.heights.size > 0;
    this.heights.set(
        frame, Math.max(MINIMUM_HEIGHT, Math.min(MAXIMUM_HEIGHT, Math.ceil(height))));
    if (waiting) {
      return;
    }
    requestAnimationFrame(() => {
      const heights = [...this.heights];
      this.heights.clear();
      this.resize(() => {
        for (const [changed, value] of heights) {
          changed.height = String(value);
        }
      });
    });
  }
}
