(function () {
  var csrf = document.body.dataset.csrf;
  var $ = function (id) { return document.getElementById(id); };
  var bar = $('prog'), phase = $('phase'), count = $('count'), log = $('log');
  var b1 = $('scan-btn'), b2 = $('scanfull'), badge = $('badge'), badgeT = $('badge-t');
  var timer = null;
  var names = { idle: 'Inactif', running: 'En cours', done: 'Terminé', error: 'Erreur', interrupted: 'Interrompu' };

  function render(s) {
    var total = s.total || 0;
    var pct = total ? Math.round((s.done / total) * 100) : (s.state === 'done' ? 100 : 0);
    bar.style.width = pct + '%';
    phase.textContent = s.state === 'running' ? ((s.phase || 'En cours') + (s.current ? ' · ' + s.current : '')) : (names[s.state] || s.state);
    count.textContent = total && s.state === 'running' ? s.done + ' / ' + total : '';
    badgeT.textContent = names[s.state] || s.state;
    badge.className = 'badge2' + (s.state === 'done' ? ' done' : (s.state === 'error' || s.state === 'interrupted' ? ' err' : ''));
    if (s.log) { log.textContent = s.log.join('\n'); log.scrollTop = log.scrollHeight; }
    if (typeof s.errors === 'number') $('st-err').textContent = s.errors;
    if (typeof s.found === 'number' && s.found > 0) $('st-found').textContent = s.found;
    var busy = s.state === 'running';
    b1.disabled = b2.disabled = busy;
    if (!busy && timer) { clearInterval(timer); timer = null; }
  }

  function poll() {
    return fetch('api.php?r=status', { cache: 'no-store' }).then(function (r) { return r.json(); }).then(function (s) { render(s); return s; }).catch(function () { return {}; });
  }
  function watch() { if (!timer) timer = setInterval(poll, 1000); poll(); }

  function start(full) {
    b1.disabled = b2.disabled = true;
    var body = new URLSearchParams({ csrf: csrf, full: full ? '1' : '' });
    fetch('api.php?r=scan', { method: 'POST', body: body }).then(function (r) {
      if (!r.ok) {
        return r.json().catch(function () { return {}; }).then(function (j) { phase.textContent = j.error || 'Échec du lancement'; b1.disabled = b2.disabled = false; });
      }
      setTimeout(watch, 600);
    }).catch(function () { phase.textContent = 'Échec du lancement'; b1.disabled = b2.disabled = false; });
  }

  b1.addEventListener('click', function () { start(false); });
  b2.addEventListener('click', function () { start(true); });
  poll().then(function (s) { if (s.state === 'running') watch(); });
})();
