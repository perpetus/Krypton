# Design

A drawing is the part of the answer people remember. Make each one for its own
subject, the way a good magazine gives every story its own page. There are no
templates here on purpose.

## Decide first

1. **What did the reader come for?** One number, one name, one comparison. That
   is the largest thing, and it stands first. Say it as a headline with a point
   ("Cold, but dry until Tuesday"), not as a topic ("Weather report").
2. **What does the subject's world look like?** Its light, materials, tools,
   places, printed matter. Take **one idea** from there and let it shape the
   colors, the type, the lines and the picture. A harbor, a loaf of bread and a
   balance sheet share nothing, so neither do their pages.
3. **What shape does the information have?** Draw it: a curve for a day, a bar
   from low to high, a route, a stack, a scale with a mark on it. Text and
   tables are for what has no shape.

Put the answers in a comment after `<title>`, one line each: `idea`, `picture`,
`moves`. Then write the page in one go and do what it says.

## Make it rich

A headline over a plain list is a draft. A finished page has

- **an opening picture** that you draw for this subject, at least a third of the
  first screen: a sky, a street, a tool, a cross section, a map, a pattern from
  its world. Build it from layers: a ground with a gradient that means
  something, the large shape, a few fine details, light on top. SVG with exact
  shapes, no clip art, and nothing that looks like an icon set.
- **three distances**: the headline and the number across the room, the drawn
  information at the table, the small details (hours, sources, a side note) with
  the nose at the paper. Give the last one its own place, such as a narrow
  column or a foot of two or three short entries.
- **one surprise** that only this subject can have: a mark on the curve where
  the train leaves, the real proportion of two things, a stamp, a ruler, the
  light of that hour.
- **life**: the picture moves a little, slowly, and the information arrives by
  drawing itself.

Use all the facts you have that a curious reader would enjoy, each in the form
that fits it. 150 to 300 lines are normal.

## Start

```html
<!doctype html>
<html lang="en" style="--seed:#b4532a; --second:#2f6f73; --display:'Fraunces Variable',Georgia,serif">
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>…</title>
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/@fontsource-variable/fraunces@6.0.4/index.css">
<link rel="stylesheet" href="/kit/1/studio.css">
<script type="module" src="/kit/1/studio.js"></script>
<style>/* Only what is special here. */</style>
<main>
  <header>…</header>
  <section>…</section>
</main>
```

Every child of `<main>` is one part. They stand below each other and arrive one
by one. `class="bleed"` lets a part run from edge to edge, for an opening
picture or a band of color.

**Color.** `--seed` is one color of the subject, `--second` an optional other
one. All the rest follows, for light and dark: `--bg`, `--panel`, `--tint` (a
quiet area), `--ink`, `--soft` (secondary text), `--line`, `--accent`,
`--accent-2`, `--on-accent`. For your own colors write `light-dark(day, night)`,
and keep text on them readable.

**Type.** `--display` is the voice of headings and big numbers, `--text` of
everything else. Plain elements are styled already: `h1`, `h2`, `h3`, `p`, `a`,
`blockquote`, `figure`, `table`, `ul`, `ol` (steps with large numerals), `dl`
(`<dl><div><dt>Wind<dd>5 km/h</div>…</dl>` is a row of values), buttons and
inputs. Classes: `.big` for the one huge number (`<p class="big">35<small>°F</small></p>`),
`.lead` for the sentence under the headline, `.label` for small names of
things, `.soft`, `.accent`, `.num`, `.chip`.

**Layout.** `.split` (two columns, narrow: one; `--a:2fr` changes the shares),
`.grid` (`--min:12rem`), `.row` (`.between`), `ul.rules`, `.panel`, `.grain` (a
fine paper texture). The space is 300 to 760 px wide. Use `cqi` and
`@container (min-width: …)`, never fixed widths.

A picture behind the headline: `<header class="bleed scene" style="color:#fff;min-height:22rem"><div
class="back"><svg viewBox="0 0 760 400" preserveAspectRatio="xMidYMax slice">…</svg></div><h1>…</header>`.
Plan the two together: the text stands on one side or on top, over nothing but
the ground, and every shape keeps out of its way, also at 340 px. Words are
always HTML, never `<text>` in the picture, apart from marks on a drawing.

**Motion.** Name what moves and the kit does it at the right moment:
`data-draw` on an SVG line or path draws it, `data-grow` (or `data-grow="up"`)
lets a bar grow, `data-pop` lets a mark appear, `data-count` counts a number up.
`--wait:.4s` and `--time:1s` adjust one. Let the picture live with your own CSS
`@keyframes`: something drifts, turns, falls, glows or flows, slowly and in a
loop (`transform-box: fill-box` makes an SVG shape turn around itself).

**Icons and pictures.** `import {icon} from '/kit/1/icons.js'` gives every Lucide
icon as SVG: `icon('wind', {size: 20})`. Draw larger pictures yourself from few,
exact shapes. Pictures from pages go in as `krypton-picture:12`.

## Typefaces with character

Load one for headings, at most one more for text. Georgia, Palatino, Arial and
the system's own look like nobody chose them. `<package>@<version>/index.css`
after `https://cdn.jsdelivr.net/npm/`:

| Voice | Package | `font-family` |
| --- | --- | --- |
| Warm, old, food and craft | `@fontsource-variable/fraunces@6.0.4` | `Fraunces Variable` |
| Elegant, culture, fashion | `@fontsource/instrument-serif@6.0.1` | `Instrument Serif` |
| Newspaper, politics, history | `@fontsource-variable/newsreader@6.0.3` | `Newsreader Variable` |
| Books, learning | `@fontsource-variable/literata@6.0.4` | `Literata Variable` |
| Lively, cities, music | `@fontsource-variable/bricolage-grotesque@6.0.3` | `Bricolage Grotesque Variable` |
| Technical, space, science | `@fontsource-variable/space-grotesk@6.0.2` | `Space Grotesk Variable` |
| Loud, sport, posters | `@fontsource-variable/big-shoulders-display@6.0.2` | `Big Shoulders Display Variable` |
| Business, neutral, products | `@fontsource-variable/hanken-grotesk@6.0.2` | `Hanken Grotesk Variable` |
| Friendly, family, health | `@fontsource-variable/outfit@6.0.1` | `Outfit Variable` |
| Measurements, code, labels | `@fontsource-variable/martian-mono@6.0.4` | `Martian Mono Variable` |

Any other from Fontsource works too. Italic: `/index.css` has the upright one,
`/wght-italic.css` (variable) or `/400-italic.css` the italic.

## What gives a page away as careless

- Equal boxes in a grid, each with an icon, a title and a sentence.
- A frame or a shadow around everything. Use space and thin rules.
- A small label above every heading, and headings that say "Overview".
- Emoji as icons, text in gradient colors, glowing blobs, purple for no reason.
- Everything centered, or everything the same size.
- Color that means nothing. Keep the accent for what matters.
- Sentences that fill space. Every word and number comes from what you found,
  and one that you don't have is left out, not guessed.
- The title of the drawing repeated inside it.

## Afterwards

The answer to `html_render` holds a picture of what the reader sees. Look at
it like a stranger: does a word stand on a shape of the picture, is anything cut
off or wrapped badly, is a contrast too weak, is there an empty hole? Fix that with `html_render`, `replaces` and `edits` only,
without writing the page again. If it's fine, leave it.
