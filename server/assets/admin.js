(function () {
  const csrf = document.body.dataset.csrf;
  const bar = document.getElementById('prog');
  const phase = document.getElementById('phase');
  const log = document.getElementById('log');
  const b1 = document.getElementById('scan');
  const b2 = document.getElementById('scanfull');
  let timer = null;

  function render(s) {
    const total = s.total || 0;
    const pct = total ? Math.round((s.done / total) * 100) : (s.state === 'done' ? 100 : 0);
    bar.style.width = pct + '%';
    const names = { idle: 'Inactif', running: 'En cours', done: 'Terminé', error: 'Erreur', interrupted: 'Interrompu' };
    phase.textContent = (names[s.state] || s.state) + (s.phase && s.state === 'running' ? ' · ' + s.phase : '')
      + (total ? ' · ' + s.done + '/' + total : '') + (s.current && s.state === 'running' ? ' · ' + s.current : '');
    if (s.log) { log.textContent = s.log.join('\n'); log.scrollTop = log.scrollHeight; }
    const busy = s.state === 'running';
    b1.disabled = b2.disabled = busy;
    if (!busy && timer) { clearInterval(timer); timer = null; }
  }

  async function poll() {
    try { render(await (await fetch('api.php?r=status', { cache: 'no-store' })).json()); } catch (e) { /* on réessaie */ }
  }

  function watch() { if (!timer) timer = setInterval(poll, 1000); poll(); }

  async function start(full) {
    const body = new URLSearchParams({ csrf: csrf, full: full ? '1' : '' });
    b1.disabled = b2.disabled = true;
    try {
      const r = await fetch('api.php?r=scan', { method: 'POST', body: body });
      if (!r.ok) { const j = await r.json().catch(() => ({})); phase.textContent = j.error || 'Échec du lancement'; b1.disabled = b2.disabled = false; return; }
    } catch (e) { phase.textContent = 'Échec du lancement'; b1.disabled = b2.disabled = false; return; }
    setTimeout(watch, 600);
  }

  b1.addEventListener('click', () => start(false));
  b2.addEventListener('click', () => start(true));
  poll().then(() => {});
  fetch('api.php?r=status', { cache: 'no-store' }).then(r => r.json()).then(s => { if (s.state === 'running') watch(); });
})();
