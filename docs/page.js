/* The IRoN page's script: the version on the download button and the test box (from GitHub's API), the before/after
 * sliders and the start-order rings. The page reads fine without it. No libraries, no trackers. */
(function () {
  'use strict';
  var API = 'https://api.github.com/repos/soul-builds/RoN-Fix/releases';
  var $ = function (id) { return document.getElementById(id); };
  var wantTest = location.hash === '#test';

  /* before / after: the slider's value is the width of the picture on top */
  document.querySelectorAll('.ba').forEach(function (f) {
    var r = f.querySelector('input');
    var set = function () { f.style.setProperty('--p', r.value + '%'); };
    r.addEventListener('input', set);
    set();
  });

  /* start orders: eight players around the map, player numbers 0-7 in the order they sit */
  var COLOUR = ['#d8423a', '#3f7fe0', '#e3c02f', '#3da64b', '#e07c2a', '#8d55c7', '#dfe5e9', '#4fc4b0'];
  document.querySelectorAll('.rings [data-r]').forEach(function (row) {
    row.dataset.r.split(' ').forEach(function (order) {
      var s = '<svg viewBox="0 0 100 100" aria-hidden="true"><circle cx="50" cy="50" r="38" fill="none" stroke="#3a444d" stroke-width="2"/>';
      order.split('').forEach(function (p, i) {
        var a = (i * 45 - 90) * Math.PI / 180;
        s += '<circle cx="' + (50 + 38 * Math.cos(a)).toFixed(1) + '" cy="' + (50 + 38 * Math.sin(a)).toFixed(1) + '" r="10" fill="' + COLOUR[+p] + '"/>';
      });
      row.insertAdjacentHTML('beforeend', s + '</svg>');
    });
  });

  /* the latest version, and the test box while a newer pre-release exists */
  function setupOf(r) { return (r.assets || []).filter(function (a) { return a.name === 'IRoN-Setup.exe'; })[0]; }
  function ver(r) { return String(r.tag_name || '').replace(/^v/, ''); }
  function mb(n) { return (n / 1048576).toFixed(1) + ' MB'; }
  function json(url) { return fetch(url, { headers: { Accept: 'application/vnd.github+json' } }).then(function (r) { if (!r.ok) throw new Error(r.status); return r.json(); }); }
  function jump() { var t = $('test'); t.scrollIntoView({ block: 'center' }); t.classList.add('flash'); }
  Promise.all([json(API + '/latest'), json(API + '?per_page=15')]).then(function (res) {
    var latest = res[0], all = res[1];
    var s = setupOf(latest);
    $('dl-meta').textContent = 'IRoN ' + ver(latest) + (s ? ' · ' + mb(s.size) : '') + ' · for Windows and the Steam version';
    var test = all.filter(function (r) { return !r.draft && r.prerelease && setupOf(r) && r.published_at > latest.published_at; })
                  .sort(function (a, b) { return a.published_at < b.published_at ? 1 : -1; })[0];
    if (!test) {
      if (wantTest) { $('dl-meta').textContent += ' · there is no test version right now: this is the newest'; }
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
