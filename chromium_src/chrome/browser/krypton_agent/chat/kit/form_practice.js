import {announcer, button, element, hasModifier, header, icon, progressBar, prose,
        showProgress, sourceButton, text} from './form_parts.js';

const longText = 140;

function face(side, value) {
  return element('div', {class: `kr-flash-face kr-flash-${side}`},
                 side === 'back' ?
                     element('span', {class: 'kr-flash-label'}, text.answer) : null,
                 element('p', {
                   class: value.length > longText ? 'kr-flash-long' : undefined,
                   dir: 'auto',
                 }, value));
}

function finish(title, detail, ...actions) {
  return element('div', {class: 'kr-form-finish'},
                 element('p', {class: 'kr-form-finish-title', tabindex: '-1'}, title),
                 detail, element('div', {class: 'kr-row'}, ...actions));
}

export function studyCards({title, cards}) {
  const status = element('span', {class: 'kr-muted kr-number'});
  const bar = progressBar();
  const stage = element('div', {class: 'kr-flash-stage'});
  const controls = element('div', {class: 'kr-flash-controls'});
  const speech = announcer();
  const learned = new Set();
  const repeated = new Set();
  let deck = cards.map((_, index) => index);
  let queue = [...deck];
  let position = 0;
  let flipped = false;
  let card = null;

  function restart(indexes) {
    deck = indexes;
    queue = [...indexes];
    learned.clear();
    repeated.clear();
    position = 0;
    show(true);
  }

  function flip() {
    if (!card) return;
    flipped = !flipped;
    card.classList.toggle('kr-flash-flipped', flipped);
    const [front, back] = card.children;
    front.setAttribute('aria-hidden', String(flipped));
    back.setAttribute('aria-hidden', String(!flipped));
    const {front: question, back: answer} = cards[queue[position]];
    speech.value = flipped ? answer : question;
    showControls(true);
  }

  function rate(known) {
    const [index] = queue.splice(position, 1);
    if (known) {
      learned.add(index);
    } else {
      repeated.add(index);
      queue.push(index);
    }
    if (position >= queue.length || (!known && queue[position] === index)) position = 0;
    show(true);
  }

  function move(step) {
    if (queue.length < 2) return;
    position = (position + step + queue.length) % queue.length;
    show(false);
  }

  function showControls(focus) {
    const single = queue.length < 2;
    const previous = button(text.previousCard, () => move(-1),
                            {className: 'kr-form-round', iconName: 'previous', iconOnly: true});
    const next = button(text.nextCard, () => move(1),
                        {className: 'kr-form-round', iconName: 'next', iconOnly: true});
    previous.disabled = next.disabled = single;
    const main = flipped ?
        [button(text.again, () => rate(false)),
         button(text.gotIt, () => rate(true), {className: 'kr-form-primary', iconName: 'check'})] :
        [button(text.showAnswer, flip, {className: 'kr-form-primary'})];
    const hadFocus = controls.contains(document.activeElement);
    controls.replaceChildren(previous, element('div', {class: 'kr-row'}, ...main), next);
    if (focus && hadFocus) main.at(-1).focus({preventScroll: true});
  }

  function showFinish() {
    card = null;
    const hadFocus = controls.contains(document.activeElement);
    const hard = [...repeated];
    const all = cards.map((_, index) => index);
    const done = finish(
        text.studied(deck.length), null,
        hard.length ? button(text.practiceRepeated(hard.length), () => restart(hard),
                             {className: 'kr-form-primary'}) : null,
        button(text.startOver, () => restart(all)));
    stage.replaceChildren(done);
    controls.replaceChildren();
    if (hadFocus) done.firstElementChild.focus({preventScroll: true});
    speech.value = '';
  }

  function show(focus) {
    status.textContent = `${learned.size} / ${deck.length}`;
    showProgress(bar, deck.map((_, index) => index < learned.size ? 'done' : ''));
    if (!queue.length) {
      showFinish();
      return;
    }
    flipped = false;
    const {front, back, source, sourceLabel} = cards[queue[position]];
    const arriving = card ? ' kr-flash-arriving' : '';
    card = element('div', {class: `kr-flash-card${arriving}`}, face('front', front), face('back', back));
    card.lastElementChild.setAttribute('aria-hidden', 'true');
    card.addEventListener('click', () => {
      if (!String(getSelection())) flip();
    });
    stage.replaceChildren(
        element('div', {
          class: 'kr-flash-pile',
          'data-below': String(Math.min(2, queue.length - 1)),
        }, card),
        element('div', {class: 'kr-flash-source'}, sourceButton(source, sourceLabel)));
    speech.value = front;
    showControls(focus);
  }

  document.addEventListener('keydown', event => {
    if (!card || hasModifier(event) || event.repeat) return;
    if (event.key === ' ' && !event.target.closest?.('button')) {
      event.preventDefault();
      flip();
    } else if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') {
      event.preventDefault();
      const direction = getComputedStyle(stage).direction === 'rtl' ? -1 : 1;
      move(event.key === 'ArrowRight' ? direction : -direction);
    }
  });

  show(false);
  const printed = element('dl', {class: 'kr-form-print'}, ...cards.flatMap(
      ({front, back, sourceLabel}) => [
        prose('dt', '', front),
        element('dd', {dir: 'auto'}, back, sourceLabel ? ` (${sourceLabel})` : null),
      ]));
  return [header(title, status), element('div', {class: 'kr-form-screen'},
                                         bar, stage, controls, speech), printed];
}

export function quiz({title, questions}) {
  const status = element('span', {class: 'kr-muted kr-number'});
  const bar = progressBar();
  const stage = element('div', {class: 'kr-quiz-stage'});
  const speech = announcer();
  let round = questions.map((_, index) => index);
  let answers = [];
  let choose = null;

  function start(indexes) {
    round = indexes;
    answers = [];
    showQuestion(true);
  }

  function updateProgress(place) {
    status.textContent = `${place} / ${round.length}`;
    showProgress(bar, round.map((question, index) =>
        index >= answers.length ? '' :
        answers[index] === questions[question].answer ? 'right' : 'wrong'));
  }

  function showResult() {
    choose = null;
    const missed = round.filter((question, index) =>
        answers[index] !== questions[question].answer);
    const list = element('ol', {class: 'kr-quiz-review'}, ...round.map((index, place) => {
      const {question, options, answer} = questions[index];
      const right = answers[place] === answer;
      return element('li', {class: right ? 'kr-quiz-right' : 'kr-quiz-wrong'},
                     icon(right ? 'check' : 'cross'),
                     element('div', {},
                             element('span', {class: 'kr-visually-hidden'},
                                     `${right ? text.correct : text.notQuite}: `),
                             prose('p', '', question),
                             prose('p', 'kr-muted', options[answer])));
    }));
    const done = finish(
        `${round.length - missed.length} / ${round.length}`, list,
        missed.length ? button(text.practiceMissed(missed.length), () => start(missed),
                               {className: 'kr-form-primary'}) : null,
        button(text.startOver, () => start(questions.map((_, index) => index))));
    done.classList.add('kr-quiz-finish');
    stage.replaceChildren(done);
    done.firstElementChild.focus({preventScroll: true});
  }

  function showQuestion(focus) {
    updateProgress(answers.length + 1);
    const item = questions[round[answers.length]];
    const options = item.options.map((option, index) => {
      const control = element('button', {type: 'button', class: 'kr-quiz-option'},
                              element('span', {class: 'kr-quiz-letter', 'aria-hidden': 'true'},
                                      String.fromCharCode(65 + index)),
                              element('span', {dir: 'auto'}, option));
      control.addEventListener('click', () => choose?.(index));
      return control;
    });
    const heading = element('h3', {dir: 'auto', id: 'kr-quiz-question', tabindex: '-1'},
                            item.question);
    const feedback = element('div', {class: 'kr-quiz-feedback'});
    choose = index => {
      if (index >= options.length) return;
      choose = null;
      answers.push(index);
      const right = index === item.answer;
      options.forEach((control, place) => {
        control.setAttribute('aria-disabled', 'true');
        if (place === item.answer) {
          control.classList.add('kr-quiz-right');
          control.append(icon('check'));
        } else if (place === index) {
          control.classList.add('kr-quiz-wrong');
          control.append(icon('cross'));
        }
      });
      updateProgress(answers.length);
      const last = answers.length === round.length;
      const next = button(last ? text.results : text.nextQuestion,
                          () => last ? showResult() : showQuestion(true),
                          {className: 'kr-form-primary'});
      const verdict = right ? text.correct : text.notQuite;
      feedback.replaceChildren(
          ...[element('p', {class: right ? 'kr-quiz-verdict-right' : 'kr-quiz-verdict-wrong'},
                      verdict),
              prose('p', '', item.explanation),
              element('div', {class: 'kr-quiz-actions'}, next,
                      sourceButton(item.source, item.sourceLabel))].filter(Boolean));
      speech.value = [verdict, right ? '' : item.options[item.answer], item.explanation]
          .filter(Boolean).join('. ');
      next.focus({preventScroll: true});
    };
    stage.replaceChildren(heading, element('div', {
      class: 'kr-quiz-options', role: 'group', 'aria-labelledby': heading.id,
    }, ...options), feedback);
    speech.value = '';
    if (focus) heading.focus({preventScroll: true});
  }

  document.addEventListener('keydown', event => {
    if (!choose || hasModifier(event) || event.repeat || event.key.length !== 1) return;
    const digit = '123456'.indexOf(event.key);
    const index = digit >= 0 ? digit : 'abcdef'.indexOf(event.key.toLowerCase());
    if (index >= 0) {
      event.preventDefault();
      choose(index);
    }
  });

  showQuestion(false);
  const printed = element('ol', {class: 'kr-form-print'}, ...questions.map(
      ({question, options, answer, explanation}) => element(
          'li', {}, prose('p', '', question),
          element('ul', {}, ...options.map(option => prose('li', '', option))),
          element('p', {dir: 'auto'}, `${text.answer}: ${options[answer]}`),
          prose('p', '', explanation))));
  return [header(title, status),
          element('div', {class: 'kr-form-screen'}, bar, stage, speech), printed];
}
