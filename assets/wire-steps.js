/* 接線圖分步驟顯示。
   用法一：連到 SVG 的 <a> 加上 data-steps="power:電源|motor:馬達"，裡面放同一張圖的 <img>
   用法二：<svg data-steps="…">…</svg>
   SVG 裡的元素標 data-s="power"（兩步都用到就寫 data-s="power motor"）；沒標或標 base 的（麵包板、模組）一直顯示。
   加 data-m 的元素（步驟裡才裝上的模組）不在該步驟時只變淡，仍看得到腳位。
   代號是數字時直接當步驟編號，否則依順序編號。手機上圖的最小寬度預設 900px，可用 style="--ws-min:1600px" 改。沒有 JS 或載入失敗時，頁面照常顯示原圖。 */
(function () {
  var css = '.ws-bar{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:10px 0;text-align:left}' +
    '.ws-bar>span{color:var(--muted,#94a3b8);font-size:.92rem;width:2.4em}' +
    '.ws-chip{background:#0b1421;color:var(--muted,#94a3b8);border:1px solid var(--line,#2d3f55);border-radius:999px;padding:6px 14px;font:inherit;font-size:.92rem;line-height:1.5;cursor:pointer}' +
    '.ws-chip[aria-pressed=true]{background:#1e3a8a;color:var(--fg,#e2e8f0);border-color:var(--blue,#3b82f6)}' +
    '.ws-box{display:block;overflow-x:auto}.ws-box svg{display:block;width:100%;height:auto;border-radius:8px}' +
    '.ws-hint{display:none;color:var(--muted,#94a3b8);font-size:.88rem;margin:0 0 8px}' +
    '@media(max-width:700px){.ws-box svg{min-width:var(--ws-min,900px)}.ws-hint{display:block}}';
  document.head.appendChild(document.createElement('style')).textContent = css;

  document.querySelectorAll('[data-steps]').forEach(function (el) {
    var svg = el.tagName.toLowerCase() === 'svg' ? el : null, cur = '';
    var bar = document.createElement('div'), hint = document.createElement('p');
    bar.className = 'ws-bar'; bar.setAttribute('role', 'group'); bar.setAttribute('aria-label', '接線步驟');
    bar.innerHTML = '<span>步驟</span>';
    hint.className = 'ws-hint'; hint.textContent = '可左右滑動看完整張圖。';

    function show() {
      bar.querySelectorAll('button').forEach(function (b) { b.setAttribute('aria-pressed', String(b.dataset.ws === cur)); });
      if (svg) svg.querySelectorAll('[data-s]').forEach(function (e) {
        var s = e.dataset.s.split(' ');
        e.style.opacity = !cur || s.indexOf(cur) >= 0 || s[0] === 'base' ? '' : e.hasAttribute('data-m') ? .55 : .07;
      });
    }
    function chip(key, text) {
      var b = document.createElement('button');
      b.type = 'button'; b.className = 'ws-chip'; b.dataset.ws = key; b.textContent = text;
      b.addEventListener('click', function () { cur = key; show(); });
      bar.appendChild(b);
    }
    chip('', '全部');
    el.getAttribute('data-steps').split('|').forEach(function (s, i) {
      var k = s.split(':');
      chip(k[0], (/^\d+$/.test(k[0]) ? k[0] : i + 1) + '. ' + k[1]);
    });

    if (svg) {
      var box = document.createElement('div'); box.className = 'ws-box';
      el.before(bar, hint, box); box.appendChild(el); show(); return;
    }
    el.before(bar, hint); show();
    var img = el.querySelector('img');
    function load() {
      fetch(el.href).then(function (r) { if (!r.ok) throw r.status; return r.text(); }).then(function (t) {
        var n = new DOMParser().parseFromString(t, 'image/svg+xml').documentElement;
        if (n.nodeName !== 'svg' || !n.querySelector('[data-s]')) throw 'svg';
        n.removeAttribute('width'); n.removeAttribute('height');
        n.setAttribute('role', 'img'); n.setAttribute('aria-label', img.alt);
        svg = document.importNode(n, true); el.classList.add('ws-box'); img.replaceWith(svg); show();
      }).catch(function () { bar.remove(); hint.remove(); });
    }
    if (!('IntersectionObserver' in window)) return load();
    new IntersectionObserver(function (es, o) {
      if (es.some(function (e) { return e.isIntersecting; })) { o.disconnect(); load(); }
    }, { rootMargin: '800px' }).observe(bar);
  });
})();
