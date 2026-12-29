/* The IRoN pages' script: links from before the page was split, folding on phones, the list of fixed bugs, the before/after sliders, the start-order rings, "send the link to your PC",
 * and from GitHub's API the version on the download button and the test box. The page reads fine without it. No libraries, no trackers. */
(function () {
  'use strict';
  var API = 'https://api.github.com/repos/soul-builds/RoN-Fix/releases';
  var $ = function (id) { return document.getElementById(id); };
  var all = function (s, r) { return [].slice.call((r || document).querySelectorAll(s)); };
  var wantTest = location.hash === '#test';
  var phone = matchMedia('(max-width: 700px)');

  /* links made when everything was one page: the start page sends them on to the page that has the place now */
  var MOVED = {
    features: 'features lobby matches fair looks mark ban who nukes presets also-lobby also-match also-looks more-maps vote delay steam nations starts damage merchant interface sharper options art taunts replay-bar replays',
    maps: 'maps map-pool',
    fixes: 'bugs stable crashes own b-crash b-freeze b-sync b-lobby b-rules b-picture b-replay',
    install: 'install cbp unsigned undo trust help'
  };
  var here = location.hash.slice(1);
  if (here && !$(here)) {
    for (var to in MOVED) {
      if (MOVED[to].split(' ').indexOf(here) >= 0) { location.replace(to + '.html#' + here); return; }
    }
  }

  /* phones: every feature and every kind of bug folds under its heading; hidden="until-found" lets the browser's own search open it */
  var folds = [];
  all('.ft, .bg, [data-fold]').forEach(function (f) {
    var h = f.querySelector('.hd h3'), body = f.querySelector('.bd, .rows, ul');
    var o = { el: f, h: h, text: h.innerHTML, body: body, open: f.hasAttribute('data-first'), b: null };
    if (!body.id) { body.id = f.id + '-text'; }
    body.addEventListener('beforematch', function () { set(o, true); });
    folds.push(o);
  });
  function set(o, open) {
    o.open = open;
    if (!phone.matches || open) { o.body.removeAttribute('hidden'); } else { o.body.setAttribute('hidden', 'until-found'); }
    if (o.b) { o.b.setAttribute('aria-expanded', open); }
  }
  function fold() {
    folds.forEach(function (o) {
      if (phone.matches && !o.b) {
        o.h.innerHTML = '<button type="button" aria-controls="' + o.body.id + '">' + o.text + '</button>';
        o.b = o.h.firstChild;
        o.b.addEventListener('click', function () { set(o, !o.open); });
      } else if (!phone.matches && o.b) { o.h.innerHTML = o.text; o.b = null; }
      set(o, o.open);
    });
  }
  /* a link to something inside a folded part opens it first */
  function show(hash) {
    var t = hash.length > 1 && $(decodeURIComponent(hash.slice(1)));
    if (!t) { return; }
    if (t.classList.contains('bg')) { pick(phone.matches ? 'all' : t.dataset.g); }
    folds.forEach(function (o) { if (o.el === t || o.el.contains(t)) { set(o, true); } });
    if (t.closest('.pc') && !t.getClientRects().length) { t = t.closest('.pc').parentElement; }
    if (!t.hidden) { t.scrollIntoView(); }
  }
  addEventListener('hashchange', function () { show(location.hash); });
  document.addEventListener('click', function (e) {
    var a = e.target.closest('a[href^="#"]');
    if (a && a.getAttribute('href') === location.hash) { show(location.hash); }
  });

  /* phones: the first three rows of "What changes", then the rest */
  var rows = all('#compare tbody tr'), more = null;
  function short() {
    if (!phone.matches || rows.length < 5) { rows.forEach(function (r) { r.classList.remove('off'); }); if (more) { more.remove(); more = null; } return; }
    if (more || more === false) { return; }
    rows.forEach(function (r, i) { r.classList.toggle('off', i > 2); });
    more = document.createElement('button'); more.type = 'button'; more.className = 'all'; more.textContent = 'Show all ' + rows.length;
    more.onclick = function () { rows.forEach(function (r) { r.classList.remove('off'); }); more.remove(); more = false; rows[3].tabIndex = -1; rows[3].focus({ preventScroll: true }); };
    rows[0].closest('table').after(more);
  }

  /* the list of fixed bugs: one kind at a time on a wide screen, only our own mistakes when asked */
  var kind = 'crash', own = $('own');
  function count(g, mine) { return all((g === 'all' ? '#bugs' : '#b-' + g) + ' .rows li' + (mine ? '[data-own="1"]' : '')).length; }
  function pick(g) { if (g) { kind = g; own.checked = false; } bugs(); }
  function bugs() {
    if (!own) { return; }
    var mine = own.checked;
    all('.rail button').forEach(function (b) { b.setAttribute('aria-pressed', !mine && b.dataset.f === kind); });
    document.querySelector('.list').classList.toggle('one', !mine && kind !== 'all');
    all('.bg').forEach(function (g) {
      all('li', g).forEach(function (l) { l.hidden = mine && l.dataset.own !== '1'; });
      var n = count(g.dataset.g, mine);
      g.querySelector('.c').textContent = n;
      g.hidden = !n || (!phone.matches && !mine && kind !== 'all' && g.dataset.g !== kind);
    });
  }
  all('.rail button').forEach(function (b) { b.querySelector('span').textContent = count(b.dataset.f); b.onclick = function () { pick(b.dataset.f); }; });
  all('[data-n]').forEach(function (n) { var a = count('all'), m = count('all', true); n.textContent = { all: a, own: m, game: a - m }[n.dataset.n]; });
  if (own) { own.addEventListener('change', bugs); }

  /* send the link to the PC: the phone's own share sheet, else the clipboard */
  var LINK = 'https://soul-builds.github.io/RoN-Fix/';   /* the start page: the one to send to a PC */
  all('[data-share]').forEach(function (b) {
    var s = b.querySelector('span'), was = s.textContent;
    var say = function (t) { s.textContent = t; $('said').textContent = t; setTimeout(function () { s.textContent = was; }, 2500); };
    var copy = function () {
      var bad = function () { say('soul-builds.github.io/RoN-Fix'); };
      try { navigator.clipboard.writeText(LINK).then(function () { say('Link copied'); }, bad); } catch (_) { bad(); }
    };
    b.addEventListener('click', function () {
      if (!navigator.share) { copy(); return; }
      navigator.share({ title: 'IRoN', text: 'IRoN, the unofficial patch for Rise of Nations: Extended Edition', url: LINK })
        .catch(function (e) { if (e.name !== 'AbortError') { copy(); } });
    });
  });
  /* the phone's bar stays away while the first screen or the install steps show the same buttons */
  if ('IntersectionObserver' in window) {
    var seen = new Set(), bar = $('fixbar');
    var io = new IntersectionObserver(function (es) {
      es.forEach(function (e) { seen[e.isIntersecting ? 'add' : 'delete'](e.target); });
      bar.classList.toggle('off', seen.size > 0);
    });
    all('.hero .get.phone, .inst, .again.phone, .say').forEach(function (e) { io.observe(e); });
  }

  /* before / after: the slider's value is the width of the picture on top */
  all('.ba').forEach(function (f) {
    var r = f.querySelector('input');
    var put = function () { f.style.setProperty('--p', r.value + '%'); };
    r.addEventListener('input', put);
    put();
  });

  /* start orders: eight players around the map, player numbers 0-7 in the order they sit */
  var COLOUR = ['#d8423a', '#3f7fe0', '#e3c02f', '#3da64b', '#e07c2a', '#8d55c7', '#dfe5e9', '#4fc4b0'];
  all('.rings [data-r]').forEach(function (row) {
    row.dataset.r.split(' ').forEach(function (order) {
      var s = '<svg viewBox="0 0 100 100" aria-hidden="true"><circle cx="50" cy="50" r="38" fill="none" stroke="#4a2f22" stroke-width="2"/>';
      order.split('').forEach(function (p, i) {
        var a = (i * 45 - 90) * Math.PI / 180;
        s += '<circle cx="' + (50 + 38 * Math.cos(a)).toFixed(1) + '" cy="' + (50 + 38 * Math.sin(a)).toFixed(1) + '" r="10" fill="' + COLOUR[+p] + '"/>';
      });
      row.insertAdjacentHTML('beforeend', s + '</svg>');
    });
  });

  function lay() { fold(); short(); bugs(); }
  phone.addEventListener('change', lay);
  lay();
  if (location.hash) { show(location.hash); }

  /* the latest version, and the test box while a newer pre-release exists */
  function setupOf(r) { return (r.assets || []).filter(function (a) { return a.name === 'IRoN-Setup.exe'; })[0]; }
  function ver(r) { return String(r.tag_name || '').replace(/^v/, ''); }
  function mb(n) { return (n / 1048576).toFixed(1) + ' MB'; }
  function json(url) { return fetch(url, { headers: { Accept: 'application/vnd.github+json' } }).then(function (r) { if (!r.ok) throw new Error(r.status); return r.json(); }); }
  function jump() { var t = $('test'); t.scrollIntoView({ block: 'center' }); t.classList.add('flash'); }
  /* only the start page shows the version and the test box */
  if (!$('dl-meta')) { return; }
  Promise.all([json(API + '/latest'), json(API + '?per_page=15')]).then(function (res) {
    var latest = res[0], list = res[1];
    var s = setupOf(latest);
    $('dl-meta').textContent = 'IRoN ' + ver(latest) + (s ? ' · ' + mb(s.size) : '') + ' · for Windows and the Steam version';
    var test = list.filter(function (r) { return !r.draft && r.prerelease && setupOf(r) && r.published_at > latest.published_at; })
                   .sort(function (a, b) { return a.published_at < b.published_at ? 1 : -1; })[0];
    if (!test) {
      if (wantTest) { $('t-none').hidden = false; }
      return;
    }
    var ts = setupOf(test);
    $('t-name').textContent = ver(test);
    $('t-dl').textContent = 'Download the ' + ver(test) + ' test version';
    $('t-dl').href = ts.browser_download_url;
    $('t-meta').textContent = 'IRoN-Setup.exe · ' + mb(ts.size) + ' ·';
    $('t-notes').href = test.html_url;
    $('test').hidden = false;
    if (wantTest) { jump(); }
  }).catch(function () {
    if (wantTest) {
      $('t-text').textContent = 'The test version could not be looked up just now. You find it on the list of all versions: the newest one marked Pre-release.';
      $('t-dl').textContent = 'All versions';
      $('test').hidden = false;
      jump();
    }
  });
})();
