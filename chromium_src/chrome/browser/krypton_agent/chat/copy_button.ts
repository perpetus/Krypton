import {button} from './dom.js';
import {icon} from './icons.js';

// A button that copies what `text` returns, and says so for a moment.
export function copyButton(
    className: string, label: string, text: () => string): HTMLButtonElement {
  const copy = button(`copy ${className}`);
  const show = (done: boolean) => {
    copy.replaceChildren(icon(done ? 'check' : 'copy'));
    copy.title = done ? 'Copied' : label;
    copy.setAttribute('aria-label', copy.title);
  };
  show(false);
  let reset = 0;
  copy.addEventListener('click', () => {
    navigator.clipboard.writeText(text())
        .then(() => {
          show(true);
          clearTimeout(reset);
          reset = setTimeout(() => show(false), 1500);
        })
        .catch(() => {});
  });
  return copy;
}
