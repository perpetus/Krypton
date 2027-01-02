document.addEventListener('click', event => {
  if (!event.isTrusted || !(event.target instanceof Element)) return;
  const credit = event.target.closest('[data-krypton-picture-source]');
  const sourceId = credit?.getAttribute('data-krypton-picture-source');
  if (sourceId && /^S[1-9][0-9]{0,3}$/.test(sourceId)) {
    window.parent.postMessage({type: 'krypton-form-source', sourceId}, '*');
  }
});
