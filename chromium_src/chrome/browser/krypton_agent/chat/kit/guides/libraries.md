# Libraries and looks

Use a library when it makes this answer clearly better: a map for places, real
notation for music, a moving simulation for physics. A drawing that plain HTML
and the kit already do well needs none.

## Where they come from

Write the public address. The browser gets the file and hands it to the drawing:

- `https://cdn.jsdelivr.net/npm/<package>@<version>/<file>` (every npm package;
  `/+esm` instead of a file gives an importable module)
- `https://cdnjs.cloudflare.com/ajax/libs/<name>/<version>/<file>`
- `https://unpkg.com/<package>@<version>/<file>`

Always give the version, such as `@3.15.1`. Addresses without one, with a `?`,
from other hosts or from a GitHub folder don't load. Scripts, modules, styles,
fonts, pictures and JSON from these hosts work, also through `fetch` and
`import`. Nothing else has a network: no map tiles, no live data, no API. Put
the data of the page or the search into the drawing yourself.

Load at most three or four libraries. Give the drawing its text and its size
before they arrive, so that it reads well while they load and if one doesn't.

## Good picks

| The answer is about | Library and file |
| --- | --- |
| Places, countries, routes | `d3-geo@3.1.2/dist/d3-geo.min.js`, `topojson-client@3.1.0/dist/topojson-client.min.js` and the shapes `world-atlas@2.0.2/countries-110m.json` or `us-atlas@3.0.1/states-10m.json` |
| Formulas | `katex@0.19.8/dist/katex.min.js` with `dist/katex.min.css` |
| Code | `@highlightjs/cdn-assets@11.13.0/highlight.min.js` with `styles/github-dark.min.css` |
| Sequences, classes, schedules | `mermaid@13.0.0/dist/mermaid.min.js` (for plain flows use `show` with `diagram`) |
| Sankey, sunburst, heat map, candles, 3D charts | `echarts@6.1.0/dist/echarts.min.js` |
| Anything in 3D | `/kit/1/lib/three/three.module.js`, with parts such as `three@0.188.0/examples/jsm/controls/OrbitControls.js` |
| Physics, mechanics | `matter-js@0.20.0/build/matter.min.js` |
| Generative pictures, simulations | `p5@2.4.0/lib/p5.min.js` |
| Molecules, proteins | `3dmol@3.0.0/build/3Dmol-min.js` |
| Music | `abcjs@6.7.3/dist/abcjs-basic-min.js` |
| Calculation, units, matrices | `mathjs@15.3.0/lib/browser/math.js` |
| Timed scenes | `gsap@3.15.1/dist/gsap.min.js`, or the kit's Motion |
| A hand-drawn look | `roughjs@4.6.6/bundled/rough.js` |
| Flags | `flag-icons@7.10.0/css/flag-icons.min.css` |
| Cards to swipe through | `swiper@14.6.0/swiper-bundle.min.js` with `swiper-bundle.min.css` |

All of them are npm packages on the first host. For three's parts add an import
map that points `three` to the kit's own copy.

## A look that fits

Let the subject decide, and not a habit. Choose one typeface with character for
headings, two or three colors with a reason, and one idea for the shapes. A
recipe, a star chart and a balance sheet shouldn't look related.

Typefaces come from Fontsource, and each is one style sheet:

| Mood | Package | `font-family` |
| --- | --- | --- |
| Neutral, interface | `@fontsource-variable/inter@6.0.2/index.css` | `Inter Variable` |
| Editorial, history, food | `@fontsource-variable/fraunces@6.0.3/index.css` | `Fraunces Variable` |
| Technical, space | `@fontsource-variable/space-grotesk@6.0.2/index.css` | `Space Grotesk Variable` |
| Friendly, learning | `@fontsource-variable/nunito@6.0.2/index.css` | `Nunito Variable` |
| Code, numbers, data | `@fontsource/ibm-plex-mono@6.0.2/400.css` | `IBM Plex Mono` |

```html
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/@fontsource-variable/fraunces@6.0.3/index.css">
<style>h1 { font-family: "Fraunces Variable", Georgia, serif; }</style>
```

Keep both light and dark readable: take colors from the kit's tokens, or give
your own in `light-dark(…, …)`. Keep text at 14 px or more, and stop motion for
`prefers-reduced-motion`.

## Check it

Look at `html_preview`. A library that didn't load shows up in its console
lines, mostly because the version or the file name is wrong.
