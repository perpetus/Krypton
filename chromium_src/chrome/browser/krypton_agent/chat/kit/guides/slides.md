# Slides

A deck is a talk, not a document. Ask yourself what the audience should believe
at the end, and let each slide take one step there. 8 to 12 slides are normal.
Find out the facts first: search and read before you write, and use real numbers
with their year.

Everything in the guide `design` holds here, too: one idea from the subject's
world, two colors, a typeface with character, pictures that you draw. Read it
first if you haven't.

## The story

1. **Cover:** the claim of the talk as a title, and one line below it.
2. **Why it matters:** one number or one sentence, as large as the slide.
3. **The middle:** each slide answers one question that the last one raised. Its
   heading is the answer, as a sentence ("CO₂ has climbed every decade since
   1958"), never a topic ("CO₂ levels").
4. **The end:** what follows from it, or what to do now. Then the sources.

## No two slides alike

Give each slide the form that its content has, and never the same form twice in
a row:

- a number as large as the slide, with one sentence
- a drawn chart or curve with the point marked on it
- a picture from edge to edge with a few words on it
- a process or a cross section, drawn
- two things side by side, in their real proportion
- a map, a timeline, a scale
- a quotation
- a short table, at most five rows
- a list, at most once in the deck, three entries

At most 30 words on a slide. What you would say aloud goes into the chat or
stays out. Every third or fourth slide breathes: a color (`class="accent"`), the
dark one (`class="dark"`), or a full picture.

## Write it

```html
<!doctype html>
<html lang="en" style="--seed:#c2410c; --second:#0e7490; --display:'Bricolage Grotesque Variable',sans-serif">
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Global warming in 2027</title>
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/@fontsource-variable/bricolage-grotesque@6.0.3/index.css">
<link rel="stylesheet" href="/kit/1/slides.css">
<script type="module" src="/kit/1/slides.js"></script>
<style>/* Only what is special here. */</style>
<main class="deck">
  <section class="cover"><div class="back"><svg viewBox="0 0 1280 720">…</svg></div>
    <h1>…</h1><p class="lead">…</p></section>
  <section><p class="big">1.5<small>°C</small></p><p class="lead">…</p></section>
  <section><h2>…</h2><svg viewBox="0 0 1104 420">…</svg></section>
  <section class="split"><div><h2>…</h2><p>…</p></div><svg>…</svg></section>
</main>
```

The kit makes the viewer: a strip of slides, full screen with "Present", printing
with one slide per page. Don't build navigation, page numbers or frames.

**A slide is 1280 × 720 pixels**, always, and scales as a whole. So use fixed
pixel sizes here, and check that everything fits: the space inside is 1104 wide
and about 560 high. Text is 30 px, `.lead` 38, `h2` 58, `h1` 104, `.big` 250.
Nothing on a slide is smaller than 20 px.

**Classes for a slide:** none (centered from top to bottom), `top`, `cover` (text
at the bottom), `full` (no margins), `split` (two columns), `tint`, `accent`,
`dark`. `<main class="deck dark">` makes the whole deck dark. All names of the
guide `design` work inside: `.big`, `.lead`, `.label`, `.soft`, `.accent`,
`.grid`, `.row`, `.panel`, `dl`, `data-draw`, `data-grow`, `data-pop`,
`data-count`. What moves starts when its slide comes.

`.back` fills a slide behind its text. Keep the text on a quiet part of it.

For charts from data, `charts` explains the canvas ones; a line or bars drawn as
SVG look better on a slide and can carry their labels directly.

Put the source in small type on the slide that uses it: `<small>NOAA, 2026</small>`.

## Look at it

The picture that you get back shows every slide. Go through them: does a text
run into a picture or out of the slide, is one almost empty, do two in a row look
alike, can you read the smallest text? Fix those with `replaces` and `edits`.

In the chat, write two or three sentences: what the deck says, and that
"Present" opens it on the whole screen. Don't list the slides again.
