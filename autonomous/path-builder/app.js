/* 模型車動作程式產生器：頁面互動 */
(function () {
  "use strict";
  var B = window.CarBuilder;
  var KEY = "carPathBuilder.v1";
  var COLORS = ["#3b82f6", "#22c55e", "#eab308", "#a855f7", "#ec4899", "#14b8a6", "#f97316", "#84cc16", "#06b6d4", "#f43f5e"];

  var state = load() || fresh("s");

  function fresh(key) {
    var p = B.PRESETS[key];
    var cfg = Object.assign({}, B.DEFAULT_CFG, { returnHome: p.returnHome });
    return { cfg: cfg, steps: p.steps.map(function (s) { return Object.assign({ angle: 90, speed: "", note: "" }, s); }) };
  }
  function load() {
    try {
      var s = JSON.parse(localStorage.getItem(KEY) || "null");
      if (s && s.cfg && Array.isArray(s.steps)) { s.cfg = Object.assign({}, B.DEFAULT_CFG, s.cfg); return s; }
    } catch (e) { /* 無法讀取就用預設 */ }
    return null;
  }
  function save() { try { localStorage.setItem(KEY, JSON.stringify(state)); } catch (e) { /* 忽略 */ } }

  var $ = function (id) { return document.getElementById(id); };
  function el(tag, attrs, kids) {
    var e = document.createElement(tag);
    Object.keys(attrs || {}).forEach(function (k) {
      if (k === "text") e.textContent = attrs[k];
      else if (k.slice(0, 2) === "on") e.addEventListener(k.slice(2), attrs[k]);
      else e.setAttribute(k, attrs[k]);
    });
    (kids || []).forEach(function (c) { if (c) e.appendChild(c); });
    return e;
  }
  function opt(v, t, sel) { var o = el("option", { value: v, text: t }); if (sel) o.selected = true; return o; }

  // ---------- 步驟表 ----------
  function renderSteps() {
    var tb = $("steps");
    tb.innerHTML = "";
    state.steps.forEach(function (s, i) {
      var tr = el("tr", { "data-i": i, onmouseenter: function () { hi(i); }, onmouseleave: function () { hi(-1); } });
      var sw = el("span", { "class": "sw" }); sw.style.background = COLORS[i % COLORS.length];
      tr.appendChild(el("td", { "class": "no" }, [sw, document.createTextNode(String(i + 1))]));

      var act = el("select", { "aria-label": "動作", onchange: function () { s.act = this.value; update(); } },
        [opt("fwd", "前進", s.act === "fwd"), opt("back", "倒車", s.act === "back"), opt("stop", "停車", s.act === "stop")]);
      tr.appendChild(el("td", {}, [act]));

      var steer = el("select", { "aria-label": "轉向", onchange: function () { var prev = B.stepAngle(state.cfg, s); s.steer = this.value; if (s.steer === "custom") s.angle = prev; update(); renderSteps(); } },
        [opt("center", "直走", s.steer === "center"), opt("left", "左轉", s.steer === "left"), opt("right", "右轉", s.steer === "right"), opt("custom", "自訂角度", s.steer === "custom")]);
      var angCell;
      if (s.steer === "custom") {
        angCell = el("span", {}, [el("input", { type: "number", min: 0, max: 180, step: 1, value: B.stepAngle(state.cfg, s), "aria-label": "伺服角度", "class": "w4",
          oninput: function () { s.angle = this.value; update(); } }), el("span", { "class": "unit", text: "°" })]);
      } else {
        angCell = el("span", { "class": "unit", text: B.stepAngle(state.cfg, s) + "°" });
      }
      tr.appendChild(el("td", { "class": "steer" }, [steer, angCell]));

      tr.appendChild(el("td", {}, [el("input", { type: "number", min: 0.1, max: 600, step: 0.1, value: s.sec, "class": "w5", "aria-label": "秒數",
        oninput: function () { s.sec = this.value; update(); } }), el("span", { "class": "unit", text: "秒" })]));

      var spd = el("input", { type: "number", min: 0, max: 255, step: 1, value: s.speed, placeholder: String(state.cfg.speed), "class": "w4", "aria-label": "速度",
        oninput: function () { s.speed = this.value; update(); } });
      if (s.act === "stop") spd.disabled = true;
      tr.appendChild(el("td", {}, [spd]));

      tr.appendChild(el("td", {}, [el("input", { type: "text", value: s.note || "", maxlength: 40, placeholder: "（選填）", "class": "note", "aria-label": "說明",
        oninput: function () { s.note = this.value; update(); } })]));

      var ops = el("td", { "class": "ops" }, [
        el("button", { type: "button", title: "上移", "aria-label": "上移", text: "↑", onclick: function () { move(i, -1); } }),
        el("button", { type: "button", title: "下移", "aria-label": "下移", text: "↓", onclick: function () { move(i, 1); } }),
        el("button", { type: "button", title: "複製這一步", "aria-label": "複製", text: "⧉", onclick: function () { state.steps.splice(i + 1, 0, Object.assign({}, s)); changed(); } }),
        el("button", { type: "button", title: "刪除", "aria-label": "刪除", "class": "del", text: "✕", onclick: function () { state.steps.splice(i, 1); changed(); } })
      ]);
      tr.appendChild(ops);
      tb.appendChild(tr);
    });
  }
  function move(i, d) {
    var j = i + d;
    if (j < 0 || j >= state.steps.length) return;
    var t = state.steps[i]; state.steps[i] = state.steps[j]; state.steps[j] = t;
    changed();
  }
  function changed() { renderSteps(); update(); }

  // ---------- 設定 ----------
  var CFG_FIELDS = ["sketch", "board", "espDir", "espPwm", "espServo", "e32Dir", "e32Pwm", "e32Servo", "e32Ain2", "pinDir", "pinPwm", "pinServo", "forwardDir", "speed", "center", "left", "right", "servoMinUs", "servoMaxUs",
    "settleMs", "startDelayMs", "pauseAtEndMs", "rounds", "pauseRoundMs", "simSpeedCm", "wheelAt30", "wheelbaseCm"];
  function showBoard() {
    var b = state.cfg.board === "esp8266" || state.cfg.board === "esp32" ? state.cfg.board : "uno";
    document.querySelectorAll("[data-board]").forEach(function (e) { e.hidden = e.getAttribute("data-board").split(" ").indexOf(b) < 0; });
  }
  function bindCfg() {
    ["c_espDir", "c_espPwm", "c_espServo"].forEach(function (id) {
      Object.keys(B.ESP_GPIO).forEach(function (d) { $(id).appendChild(opt(d, d + "（GPIO" + B.ESP_GPIO[d] + "）")); });
    });
    ["c_e32Dir", "c_e32Pwm", "c_e32Servo", "c_e32Ain2"].forEach(function (id) {
      B.E32_PINS.forEach(function (n) { $(id).appendChild(opt(String(n), B.e32Label(n) + "（GPIO" + n + "）")); });
    });
    CFG_FIELDS.forEach(function (k) {
      var inp = $("c_" + k);
      if (!inp) return;
      inp.value = state.cfg[k];
      inp.addEventListener("input", function () {
        state.cfg[k] = (inp.type === "number") ? Number(inp.value) : inp.value;
        if (k === "speed" || k === "center" || k === "left" || k === "right") renderSteps();
        if (k === "board") showBoard();
        update();
      });
    });
    var rh = $("c_returnHome");
    rh.checked = !!state.cfg.returnHome;
    rh.addEventListener("change", function () { state.cfg.returnHome = rh.checked; update(); });
    var sh = $("c_espShifter");
    sh.checked = state.cfg.espShifter !== false;
    sh.addEventListener("change", function () { state.cfg.espShifter = sh.checked; update(); });
    showBoard();
  }
  function syncCfgInputs() {
    CFG_FIELDS.forEach(function (k) { var inp = $("c_" + k); if (inp) inp.value = state.cfg[k]; });
    $("c_returnHome").checked = !!state.cfg.returnHome;
    $("c_espShifter").checked = state.cfg.espShifter !== false;
    showBoard();
  }

  // ---------- 預覽 ----------
  var SVGNS = "http://www.w3.org/2000/svg";
  function svgEl(tag, attrs) { var e = document.createElementNS(SVGNS, tag); Object.keys(attrs).forEach(function (k) { e.setAttribute(k, attrs[k]); }); return e; }
  function renderPreview(sim) {
    var svg = $("preview");
    while (svg.firstChild) svg.removeChild(svg.firstChild);
    var xs = [0], ys = [0];
    sim.segs.forEach(function (g) { g.pts.forEach(function (p) { xs.push(p[0]); ys.push(p[1]); }); });
    var minX = Math.min.apply(null, xs) - 25, maxX = Math.max.apply(null, xs) + 25;
    var minY = Math.min.apply(null, ys) - 25, maxY = Math.max.apply(null, ys) + 25;
    var w = Math.max(maxX - minX, 100), h = Math.max(maxY - minY, 100);
    var cx = (minX + maxX) / 2, cy = (minY + maxY) / 2;
    minX = cx - w / 2; minY = cy - h / 2;
    // SVG y 向下：用 transform 翻轉
    svg.setAttribute("viewBox", [minX, -(minY + h), w, h].join(" "));
    var g = svgEl("g", { transform: "scale(1,-1)" });
    svg.appendChild(g);
    var step = w > 600 ? 100 : 50;
    var s = Math.max(w, h) / 400;          // 線寬隨縮放
    for (var gx = Math.ceil(minX / step) * step; gx <= minX + w; gx += step)
      g.appendChild(svgEl("line", { x1: gx, y1: minY, x2: gx, y2: minY + h, stroke: "#1e2d40", "stroke-width": s }));
    for (var gy = Math.ceil(minY / step) * step; gy <= minY + h; gy += step)
      g.appendChild(svgEl("line", { x1: minX, y1: gy, x2: minX + w, y2: gy, stroke: "#1e2d40", "stroke-width": s }));
    $("grid-note").textContent = "格線每格 " + step + " cm";

    // 原路返回畫在底層（橘色寬底光），前進路徑疊在上面
    [true, false].forEach(function (layerBack) {
      sim.segs.forEach(function (seg) {
        if (seg.back !== layerBack || seg.act === "stop" || seg.pts.length < 2) return;
        var pts = seg.pts.map(function (p) { return p[0].toFixed(1) + "," + p[1].toFixed(1); }).join(" ");
        g.appendChild(svgEl("polyline", { points: pts, fill: "none",
          stroke: seg.back ? "#fb923c" : COLORS[seg.i % COLORS.length],
          "stroke-opacity": seg.back ? 0.38 : 1, "stroke-width": (seg.back ? 9 : 3.2) * s,
          "stroke-linecap": "round", "stroke-linejoin": "round",
          "class": "seg", "data-i": seg.i, "data-back": seg.back ? 1 : 0 }));
      });
    });
    // 步驟編號
    sim.segs.forEach(function (seg) {
      if (seg.back) return;
      var p = seg.pts[Math.floor(seg.pts.length / 2)];
      var lab = svgEl("g", { transform: "translate(" + p[0] + "," + p[1] + ") scale(" + s + "," + (-s) + ")" });
      lab.appendChild(svgEl("circle", { r: 9, fill: COLORS[seg.i % COLORS.length], stroke: "#07111e", "stroke-width": 2 }));
      var t = svgEl("text", { y: 4, "text-anchor": "middle", "font-size": 11, "font-weight": 700, fill: "#07111e" });
      t.textContent = String(seg.i + 1);
      lab.appendChild(t);
      g.appendChild(lab);
    });
    // 起點與車頭
    function car(pt, th, fill, label) {
      var c = svgEl("g", { transform: "translate(" + pt.x + "," + pt.y + ") rotate(" + (th * 180 / Math.PI - 90) + ")" });
      c.appendChild(svgEl("rect", { x: -6, y: -8, width: 12, height: 20, rx: 3, fill: fill, stroke: "#07111e", "stroke-width": 1.2 * s }));
      c.appendChild(svgEl("path", { d: "M-5 12 L0 18 L5 12 Z", fill: fill }));
      g.appendChild(c);
      var tx = svgEl("g", { transform: "translate(" + (pt.x + 14 * s) + "," + (pt.y) + ") scale(" + s + "," + (-s) + ")" });
      var t = svgEl("text", { "font-size": 12, fill: "#e2e8f0" }); t.textContent = label;
      tx.appendChild(t); g.appendChild(tx);
    }
    car({ x: 0, y: 0 }, Math.PI / 2, "#e2e8f0", "起點");
    car(sim.endFwd, sim.endFwd.th, "#3b82f6", state.cfg.returnHome ? "終點（停 " + (state.cfg.pauseAtEndMs / 1000) + " 秒後返回）" : "終點");
  }
  function hi(i) {
    document.querySelectorAll("#preview .seg").forEach(function (p) {
      p.style.opacity = (i < 0 || Number(p.getAttribute("data-i")) === i) ? "" : 0.15;
    });
    document.querySelectorAll("#steps tr").forEach(function (tr) { tr.classList.toggle("hl", Number(tr.getAttribute("data-i")) === i); });
  }

  // ---------- 更新 ----------
  function update() {
    var cfg = state.cfg;
    var warn = B.validate(cfg, state.steps);
    $("warn").hidden = !warn.length;
    $("warn").innerHTML = warn.map(function (w) { return "⚠ " + w; }).join("<br>");
    var sim = B.simulate(cfg, state.steps);
    renderPreview(sim);
    var sec = Math.round(sim.totalMs / 100) / 10;
    var dx = Math.hypot(sim.endFwd.x, sim.endFwd.y);
    $("summary").innerHTML = "共 <b>" + state.steps.length + "</b> 步・全程約 <b>" + sec + "</b> 秒（含開機等待）・終點離起點約 <b>" + Math.round(dx) + "</b> cm（示意）";
    var now = new Date();
    var stamp = now.getFullYear() + "-" + String(now.getMonth() + 1).padStart(2, "0") + "-" + String(now.getDate()).padStart(2, "0");
    var code = B.genCode(cfg, state.steps, stamp);
    $("code").textContent = code;
    var name = B.sanitizeName(cfg.sketch);
    $("dl").textContent = "下載 " + name + ".ino";
    $("folder-note").textContent = name;
    $("dl").disabled = !!warn.length;
    save();
  }

  // ---------- 按鈕 ----------
  function init() {
    var ps = $("presets");
    Object.keys(B.PRESETS).forEach(function (k) {
      ps.appendChild(el("button", { type: "button", "class": "chip", text: B.PRESETS[k].name, onclick: function () {
        if (!confirm("載入「" + B.PRESETS[k].name + "」？目前的步驟會被取代。")) return;
        var keep = state.cfg; state = fresh(k);
        Object.keys(keep).forEach(function (c) { if (c !== "returnHome") state.cfg[c] = keep[c]; });
        syncCfgInputs(); changed();
      } }));
    });
    $("add").addEventListener("click", function () {
      state.steps.push({ act: "fwd", steer: "center", angle: state.cfg.center, sec: 1, speed: "", note: "" });
      changed();
    });
    $("clear").addEventListener("click", function () {
      if (!confirm("清空所有步驟？")) return;
      state.steps = []; changed();
    });
    $("reset-cfg").addEventListener("click", function () {
      if (!confirm("把「進階設定」全部還原成預設值？")) return;
      var rh = state.cfg.returnHome, bd = state.cfg.board; state.cfg = Object.assign({}, B.DEFAULT_CFG, { returnHome: rh, board: bd });
      syncCfgInputs(); changed();
    });
    $("copy").addEventListener("click", function () {
      var b = this;
      navigator.clipboard.writeText($("code").textContent).then(function () { b.textContent = "已複製"; setTimeout(function () { b.textContent = "複製程式"; }, 1500); });
    });
    $("dl").addEventListener("click", function () {
      var name = B.sanitizeName(state.cfg.sketch);
      var blob = new Blob([$("code").textContent], { type: "text/plain;charset=utf-8" });
      var a = el("a", { href: URL.createObjectURL(blob), download: name + ".ino" });
      document.body.appendChild(a); a.click();
      setTimeout(function () { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
    });
    bindCfg();
    changed();
  }
  init();
})();
