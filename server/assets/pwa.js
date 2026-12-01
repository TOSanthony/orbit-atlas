(function () {
  if ('serviceWorker' in navigator && window.isSecureContext) navigator.serviceWorker.register('sw.js').catch(function () {});
  var btn = document.getElementById('install'), ev = null;
  if (!btn) return;
  var standalone = window.matchMedia('(display-mode: standalone)').matches || navigator.standalone;
  var ios = /iphone|ipad|ipod/i.test(navigator.userAgent);
  if (standalone) return;
  window.addEventListener('beforeinstallprompt', function (e) { e.preventDefault(); ev = e; btn.hidden = false; });
  window.addEventListener('appinstalled', function () { btn.hidden = true; });
  if (ios) { btn.hidden = false; }
  btn.addEventListener('click', function () {
    if (ev) { ev.prompt(); ev = null; btn.hidden = true; }
    else if (ios) { alert('Sur iPhone : touche le bouton Partager, puis « Sur l’écran d’accueil ».'); }
  });
})();
