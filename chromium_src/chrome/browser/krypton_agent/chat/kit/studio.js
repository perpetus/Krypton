// Brings a drawing made with studio.css to life: its parts arrive when the
// reader gets to them, lines draw themselves and numbers count up. A drawing
// only names what moves; see the guide `design`.

import {whileVisible} from './ui.js';

const root = document.documentElement;
const COUNT_TIME = 900;
// Motion for its own sake ends, so that a card nobody looks at costs nothing.
const AMBIENT_TIME = 12000;

// Lengths are shares of the whole line, whatever its real one is.
for (const line of document.querySelectorAll('[data-draw]')) {
  line.setAttribute('pathLength', '1');
}

// Counts the first number of a text up to its value, and keeps how it's written.
function countUp(node) {
  const written = node.textContent;
  const match = /\d[\d.,\u00a0\u202f]*\d|\d/.exec(written);
  if (!match) return;
  const decimals = /[.,](\d{1,2})$/.exec(match[0])?.[1].length ?? 0;
  const target = Number(match[0].replace(/[^\d]/g, '')) / 10 ** decimals;
  const format = new Intl.NumberFormat(undefined, {
    minimumFractionDigits: decimals, maximumFractionDigits: decimals,
    useGrouping: /\d[.,\u00a0\u202f]\d{3}/.test(match[0]),
  });
  const before = written.slice(0, match.index);
  const after = written.slice(match.index + match[0].length);
  node.setAttribute('aria-label', written.trim());
  // The final width from the start, so that nothing beside it moves.
  node.style.minInlineSize = `${node.getBoundingClientRect().width}px`;
  let started;
  const stop = whileVisible(active => {
    if (!active && started !== undefined) finish();
  });
  function finish() {
    node.textContent = written;
    stop();
  }
  function step(now) {
    started ??= now;
    const progress = Math.min(1, (now - started) / COUNT_TIME);
    if (progress === 1 || !node.isConnected) return finish();
    node.textContent = before + format.format(target * (1 - (1 - progress) ** 4)) + after;
    requestAnimationFrame(step);
  }
  requestAnimationFrame(step);
}

function arrive(part) {
  if (part.hasAttribute('data-in')) return;
  part.setAttribute('data-in', '');
  for (const number of [part, ...part.querySelectorAll('[data-count]')]) {
    if (number.hasAttribute('data-count') && !number.childElementCount) countUp(number);
  }
}

// In its own tab, and in the picture that the model gets, all of it is there.
const embedded = window.parent !== window;
const calm = matchMedia('(prefers-reduced-motion: reduce)').matches;
const parts = [...document.querySelectorAll('main > *')];
if (embedded && !calm && parts.length) {
  root.setAttribute('data-moves', '');
  const seen = new IntersectionObserver(entries => {
    for (const {target, isIntersecting} of entries) {
      if (isIntersecting) {
        seen.unobserve(target);
        arrive(target);
      }
    }
  }, {threshold: .12});
  let waiting = true;
  whileVisible(active => {
    if (!active || !waiting) return;
    waiting = false;
    parts.forEach(part => seen.observe(part));
    // Nothing may stay hidden, for example a part taller than the window.
    setTimeout(() => parts.forEach(arrive), 6000);
  });
}

// Endless animations rest after a while, and go on under the pointer.
let rest = 0;
const resting = new Set();
function play() {
  clearTimeout(rest);
  for (const animation of resting) {
    if (animation.playState === 'paused') animation.play();
  }
  resting.clear();
  rest = setTimeout(() => {
    for (const animation of document.getAnimations()) {
      if (animation.playState === 'running' &&
          animation.effect?.getComputedTiming().iterations === Infinity) {
        animation.pause();
        resting.add(animation);
      }
    }
  }, AMBIENT_TIME);
}
root.addEventListener('pointerenter', play);
whileVisible(active => {
  if (active) play();
});
