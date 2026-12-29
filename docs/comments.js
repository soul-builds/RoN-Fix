/* The comments on the IRoN page. The server (../comments in the repository) checks every comment before it shows; this only sends and draws them.
 * No libraries, no trackers, no cookies. Everything people wrote is put in as plain text, never as HTML. */
(function () {
  'use strict';
  var API = /^(127\.0\.0\.1|localhost)$/.test(location.hostname) ? '/api' : 'https://iron-comments.ronfix-logs.workers.dev';
  var $ = function (id) { return document.getElementById(id); };
  var form = $('say'), list = $('posts'), none = $('c-none'), more = $('c-more'), status = $('c-status'), post = $('c-post');
  var oldest = 0;

  function el(tag, cls, text) {
    var e = document.createElement(tag);
    if (cls) { e.className = cls; }
    if (text !== undefined) { e.textContent = text; }
    return e;
  }
  function say(text, bad) { status.textContent = text; status.className = bad ? 'status bad' : 'status'; }
  function call(path, body) {
    var o = body ? { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) } : {};
    return fetch(API + path, o).then(function (r) {
      return r.json().then(function (j) {
        if (!r.ok) { var e = new Error(j.error || 'failed'); e.said = j.error; throw e; }
        return j;
      });
    });
  }

  function one(c) {
    var li = el('li'), head = el('div', 'who-said'), when = el('time');
    head.appendChild(c.owner ? el('b', 'soul', 'Soul, who makes IRoN') : el('b', '', c.name || 'A player'));
    var d = new Date(c.ts * 1000);
    when.dateTime = d.toISOString();
    when.textContent = d.toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric' });
    head.appendChild(when);
    if (!c.owner) {
      var flag = el('button', 'flag', 'Report');
      flag.type = 'button';
      flag.addEventListener('click', function () {
        flag.disabled = true;
        call('/v1/report', { id: c.id }).then(function () { flag.textContent = 'Reported, thank you'; },
          function (e) { flag.textContent = e.said || 'Not sent'; });
      });
      head.appendChild(flag);
    }
    li.appendChild(head);
    li.appendChild(el('p', 'words', c.body));
    if (c.replies && c.replies.length) {
      var under = el('ol');
      c.replies.forEach(function (r) { under.appendChild(one(r)); });
      li.appendChild(under);
    }
    return li;
  }

  function load() {
    more.disabled = true;
    call('/v1/comments' + (oldest ? '?before=' + oldest : '')).then(function (j) {
      j.comments.forEach(function (c) { list.appendChild(one(c)); oldest = c.id; });
      none.textContent = 'Nobody has written yet. Be the first.';
      none.hidden = list.children.length > 0;
      more.hidden = !j.more;
      more.disabled = false;
    }).catch(function () {
      none.textContent = 'Comments can’t be reached just now. Please try again later.';
      none.hidden = false;
      more.hidden = true;
    });
  }

  /* a small sum the browser works out before posting: it costs a person a moment and a flood of them a great deal */
  function zeros(bytes) {
    var n = 0;
    for (var i = 0; i < bytes.length; i++) {
      if (bytes[i] === 0) { n += 8; continue; }
      return n + Math.clz32(bytes[i]) - 24;
    }
    return n;
  }
  function solve(challenge, bits) {
    var enc = new TextEncoder(), next = 0;
    function round() {
      var from = next, tries = [];
      for (var i = 0; i < 512; i++) { tries.push(crypto.subtle.digest('SHA-256', enc.encode(challenge + ':' + (from + i)))); }
      next = from + 512;
      return Promise.all(tries).then(function (all) {
        for (var k = 0; k < all.length; k++) {
          if (zeros(new Uint8Array(all[k])) >= bits) { return from + k; }
        }
        return round();
      });
    }
    return round();
  }

  form.addEventListener('submit', function (e) {
    e.preventDefault();
    var text = $('c-text').value.trim();
    if (text.length < 2) { say('Write something first.', true); $('c-text').focus(); return; }
    post.disabled = true;
    say('Sending…');
    call('/v1/challenge').then(function (c) {
      return solve(c.challenge, c.bits).then(function (n) {
        return call('/v1/comments', { name: $('c-name').value, text: text, challenge: c.challenge, nonce: n, web: $('c-web').value });
      });
    }).then(function (j) {
      $('c-text').value = '';
      count();
      if (j.comment) {
        list.insertBefore(one(j.comment), list.firstChild);
        none.hidden = true;
        say('Thank you. Your comment is up.');
      } else {
        say('Thank you. Your comment is waiting for a check and may not appear.');
      }
    }).catch(function (err) {
      say(err.said || 'Not sent: comments can’t be reached just now. Your text is still here.', true);
    }).then(function () { post.disabled = false; });
  });

  function count() { var n = $('c-text').value.length; $('c-left').textContent = n > 700 ? (1000 - n) + ' characters left' : ''; }
  $('c-text').addEventListener('input', count);
  more.addEventListener('click', load);
  /* the server is only asked once somebody gets near the comments: most visitors of the start page don't scroll that far */
  if ('IntersectionObserver' in window) {
    var near = new IntersectionObserver(function (seen) {
      if (seen.some(function (x) { return x.isIntersecting; })) { near.disconnect(); load(); }
    }, { rootMargin: '600px 0px' });
    near.observe($('comments'));
  } else { load(); }
})();
