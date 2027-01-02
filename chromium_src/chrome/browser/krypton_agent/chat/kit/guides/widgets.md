# Things to operate

For a drawing that the reader changes: a calculator, a slider on a model, a
filter, a small game. Read `design` first, which has the page and its look. This
is about the working parts.

- Show the result first and large, with sensible values already in. The controls
  follow in the order people use them, and keep their labels visible.
- The result changes at once with every input. Motion may follow it, never hold
  it up.
- Plan for an empty field, a wrong one and a result that doesn't exist, and say
  in the result what to do then.
- Use native inputs and buttons. They work with the keyboard, and the kit has
  styled them.
- Treat text from pages as data: `textContent`, never `innerHTML`.

```html
<section class="panel split">
  <div><p class="label">Monthly payment</p>
    <output class="big" id="result" for="sum years"></output>
    <p class="soft" id="detail"></p></div>
  <form>
    <label>Loan <input id="sum" type="range" min="50" max="600" value="240"> <output id="sum-out" for="sum"></output></label>
    <label>Years <input id="years" type="number" min="1" max="40" value="25"></label>
  </form>
</section>
<script type="module">
import {slider} from '/kit/1/ui.js';
const [sum, years, result, detail] = ['sum', 'years', 'result', 'detail'].map(id => document.getElementById(id));
const money = new Intl.NumberFormat(undefined, {style: 'currency', currency: 'EUR', maximumFractionDigits: 0});
function update() {
  if (!years.value || !years.validity.valid) {
    result.value = '–';
    detail.textContent = 'Enter 1 to 40 years.';
    return;
  }
  const months = years.valueAsNumber * 12, rate = .036 / 12, loan = sum.valueAsNumber * 1000;
  const payment = loan * rate / (1 - (1 + rate) ** -months);
  result.value = money.format(payment);
  detail.textContent = `${money.format(payment * months - loan)} of it is interest.`;
}
slider(sum, document.getElementById('sum-out'), value => money.format(value * 1000));
document.querySelector('form').addEventListener('input', update);
update();
</script>
```

## Kit helpers

Load helpers before calling them. Named imports and `addEventListener`
keep each dependency visible and avoid relying on inline handlers. Loading
`ui.js` also exposes its helpers as globals for older renders.

| Helper from `/kit/1/ui.js` | Use |
| --- | --- |
| `tabs(list)` | Give the list `role="tablist"`, tabs `role="tab"` and `aria-controls`, and panels the corresponding ID and `role="tabpanel"`. Supports arrows, Home and End. |
| `toggle(button, onChange)` | Provide a button with `aria-pressed`. The helper updates it and calls `onChange(enabled)`. |
| `slider(input, output, format)` | Bind a labelled range input to an output. The formatter runs on input. |
| `segmented(group, onChange)` | Use labelled radios sharing a name inside `.kr-segments`. Receives the checked value. |
| `sortableTable(table)` | Put a button in each sortable heading. Sorts the first body and updates `aria-sort`. |
| `whileVisible(callback)` | Receives the current active state and changes to it. Run loops only while active and call the returned unsubscribe function on cleanup. |

`.kr-card` gives a region a panel surface. Use `.kr-row` for wrapping controls
and `.kr-stack` for simple vertical groups. A `.kr-tooltip` can expose a
direct `[role="tooltip"]` child on hover and focus. Keep essential directions
in the page itself.

For linked views that need a component tree, use an import map before the
module script. The kit ships Preact, hooks, and htm at
`/kit/1/lib/preact/preact.mjs`,
`/kit/1/lib/preact/hooks.mjs`, and `/kit/1/lib/htm/htm.mjs`.
Keep page-sourced strings in escaped interpolation.

Call `suggestPrompt(text)` directly from a user-activated click. A button
label such as “Draft a question about Team pricing” tells the reader what it
will do. It fills the chat prompt and the user decides whether to send it.
Keep credentials, codes, and private input out of suggestions.

```js
import {suggestPrompt} from '/kit/1/ui.js';
import {icon, brand} from '/kit/1/icons.js';

const button = document.querySelector('#draft');
const glyph = icon('calendar', {size: 16});
if (glyph) button.prepend(glyph);
button.addEventListener('click', () => suggestPrompt('Draft a schedule'));

const logo = await brand('github', {label: 'GitHub', color: 'brand'});
if (logo) document.querySelector('#source-logo').append(logo);
```

`icon()` takes a Lucide name. `brand()` loads the matching Simple Icons
group on demand and takes an upstream slug. Both return SVG elements or
`null`. Supply a label for a standalone icon, or use visible text beside a
decorative one. Logos identify brands. Preserve their proportions and use
the official color or an approved monochrome version.
