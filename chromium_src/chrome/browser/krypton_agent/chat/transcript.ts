// The conversation as the browser reports it.

import {connection} from './connection.js';
import {button, duration, element} from './dom.js';
import {Drawings} from './drawings.js';
import {icon} from './icons.js';
import {MessageView, progressLine} from './message_view.js';
import {TranscriptCallbackRouter} from './transcript.mojom-webui.js';
import type {SourceCitation, TranscriptColors, TranscriptItem} from './transcript.mojom-webui.js';

// Closer to the end than this still counts as the end.
const END_DISTANCE = 48;

const scroller = document.scrollingElement ?? document.documentElement;

// Keeps the end of the chat in view, until the user scrolls away from it.
class Follower {
  private following = true;
  private readonly toEnd = button('to-end');

  constructor() {
    this.toEnd.append(icon('down'));
    this.toEnd.title = 'Go to the end';
    this.toEnd.setAttribute('aria-label', this.toEnd.title);
    this.toEnd.hidden = true;
    this.toEnd.addEventListener('click', () => this.jump());
    document.body.append(this.toEnd);
    window.addEventListener('scroll', () => {
      this.following = this.atEnd();
      this.update();
    }, {passive: true});
    window.addEventListener('resize', () => this.keep(() => {}), {passive: true});
  }

  // Runs `change`, and stays at the end if the page was there.
  keep(change: () => void) {
    change();
    if (this.following) {
      scroller.scrollTop = scroller.scrollHeight;
    }
    this.update();
  }

  jump() {
    this.following = true;
    this.keep(() => {});
  }

  private atEnd(): boolean {
    return scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < END_DISTANCE;
  }

  private update() {
    this.toEnd.hidden = this.following || this.atEnd();
  }
}

class Transcript {
  private readonly messages = new Map<string, MessageView>();
  private readonly changed = new Set<MessageView>();
  private readonly follower = new Follower();
  private readonly drawings = new Drawings(grow => this.follower.keep(grow));
  // Stands at the end until the answer has something to show.
  private readonly waiting = element('article', 'assistant waiting');
  private readonly waitingClock = element('span', 'clock');
  private since = 0;
  private ticker = 0;

  constructor(private readonly root: Element) {
    this.waiting.append(progressLine(this.waitingClock));
    document.addEventListener('visibilitychange', () => this.updateClock());
  }

  append(id: string, text: string) {
    if (this.messages.has(id)) {
      return;
    }
    const message = new MessageView(id, text);
    this.messages.set(id, message);
    this.root.append(message.root);
    this.showTime();
    this.placeWaiting();
    if (id.startsWith('user-')) {
      this.follower.jump();
    }
    this.schedule(message);
  }

  change(id: string, edit: (message: MessageView) => void) {
    const message = this.messages.get(id);
    if (message) {
      edit(message);
      this.schedule(message);
    }
  }

  showDrawing(id: string, renderId: string, title: string, height: number, offset: number) {
    this.change(id, message => {
      const card = this.drawings.add(renderId, title, height);
      if (card) {
        message.addDrawing(offset, card);
      }
    });
  }

  replaceDrawing(old: string, id: string, title: string, height: number) {
    this.drawings.replace(old, id, title, height);
  }

  // `since` is when the running answer began, or zero while none runs.
  setWorking(since: number) {
    this.since = since;
    this.placeWaiting();
    this.updateClock();
  }

  setDark(dark: boolean) {
    this.drawings.setDark(dark);
  }

  private newest(): MessageView|undefined {
    return [...this.messages.values()].pop();
  }

  private placeWaiting() {
    this.follower.keep(() => {
      if (this.since && !this.newest()?.isAnswer) {
        this.root.append(this.waiting);
      } else {
        this.waiting.remove();
      }
    });
  }

  private updateClock() {
    clearInterval(this.ticker);
    if (!this.since || document.hidden) {
      return;
    }
    this.showTime();
    this.ticker = setInterval(() => this.showTime(), 1000);
  }

  private showTime() {
    if (this.since) {
      const time = duration(Date.now() - this.since);
      this.waitingClock.textContent = time;
      this.newest()?.setClock(time);
    }
  }

  // Text arrives in small pieces. They show together, once per frame.
  private schedule(message: MessageView) {
    const waiting = this.changed.size > 0;
    this.changed.add(message);
    if (waiting) {
      return;
    }
    requestAnimationFrame(() => {
      const messages = [...this.changed];
      this.changed.clear();
      this.follower.keep(() => messages.forEach(changed => changed.render()));
    });
  }
}

function cssColor(argb: number): string {
  return `rgb(${(argb >> 16) & 255} ${(argb >> 8) & 255} ${argb & 255})`;
}

// Without `colors` the style sheet's own ones for light and dark apply.
function setColors(colors: TranscriptColors|null) {
  const variables = {
    '--background': colors && cssColor(colors.background),
    '--border': colors && cssColor(colors.border),
    '--text': colors && cssColor(colors.text),
    // An accent is made for fills. Links are text, so they need more contrast.
    '--link': colors && `color-mix(in oklab, ${cssColor(colors.accent)} 72%, var(--text))`,
  };
  const {style} = document.documentElement;
  for (const [name, value] of Object.entries(variables)) {
    style.setProperty(name, value);
  }
}

const root = document.querySelector('#transcript');
if (root) {
  const transcript = new Transcript(root);
  const router = new TranscriptCallbackRouter();
  router.append.addListener((id: string, text: string) => transcript.append(id, text));
  router.update.addListener((id: string, text: string) => {
    transcript.change(id, message => message.setText(text));
  });
  router.finish.addListener((id: string, worked: number) => {
    transcript.change(id, message => message.finish(worked));
  });
  router.setSources.addListener((id: string, sources: SourceCitation[]) => {
    transcript.change(id, message => message.setSources(sources));
  });
  router.setItem.addListener((id: string, item: TranscriptItem) => {
    transcript.change(id, message => message.setItem(item));
  });
  router.setWorking.addListener((since: number) => transcript.setWorking(since));
  router.showHtml.addListener(
      (id: string, renderId: string, title: string, height: number, offset: number) =>
          transcript.showDrawing(id, renderId, title, height, offset));
  router.replaceHtml.addListener(
      (old: string, id: string, title: string, height: number) =>
          transcript.replaceDrawing(old, id, title, height));
  router.setTheme.addListener((dark: boolean, colors: TranscriptColors|null) => {
    document.documentElement.dataset['theme'] = dark ? 'dark' : 'light';
    setColors(colors);
    transcript.setDark(dark);
  });
  connection.connect(router.$.bindNewPipeAndPassRemote());
}
