/* Wi-Fi 遙控程式產生器：頁面互動 */
(function () {
  "use strict";
  var B = window.WifiBuilder;
  var KEY = "wifiBuilder.v1";
  var $ = function (id) { return document.getElementById(id); };

  var cfg = load();

  function load() {
    try {
      var s = JSON.parse(localStorage.getItem(KEY) || "null");
      if (s && typeof s === "object") return Object.assign({}, B.DEFAULT_CFG, s);
    } catch (e) { /* 無法讀取就用預設 */ }
    return Object.assign({}, B.DEFAULT_CFG);
  }
  function save() { try { localStorage.setItem(KEY, JSON.stringify(cfg)); } catch (e) { /* 忽略 */ } }

  function el(tag, attrs, text) {
    var e = document.createElement(tag);
    Object.keys(attrs || {}).forEach(function (k) { e.setAttribute(k, attrs[k]); });
    if (text != null) e.textContent = text;
    return e;
  }

  // ---------- 操控方式 ----------
  function renderModes() {
    var box = $("modes");
    box.innerHTML = "";
    Object.keys(B.MODES).forEach(function (k) {
      var m = B.MODES[k];
      var lab = el("label", { "class": "mode" });
      var r = el("input", { type: "radio", name: "mode", value: k });
      r.checked = cfg.mode === k;
      r.addEventListener("change", function () { cfg.mode = k; update(); });
      var t = el("b", null, m.name);
      t.appendChild(el("span", { "class": "en" }, m.en));
      lab.appendChild(r); lab.appendChild(t); lab.appendChild(el("span", { "class": "d" }, m.desc));
      box.appendChild(lab);
    });
  }

  // ---------- 主題色 ----------
  function renderThemes() {
    var box = $("themes");
    box.innerHTML = "";
    Object.keys(B.THEMES).forEach(function (k) {
      var t = B.THEMES[k];
      var lab = el("label", { "class": "chip pick" });
      var r = el("input", { type: "radio", name: "color", value: k });
      r.checked = cfg.color === k;
      r.addEventListener("change", function () { cfg.color = k; update(); });
      lab.appendChild(r);
      lab.appendChild(el("i", { "class": "dot", style: "background:" + t.accent }));
      lab.appendChild(document.createTextNode(t.name));
      box.appendChild(lab);
    });
  }

  // ---------- 自訂按鈕列 ----------
  function renderAux() {
    var box = $("aux-rows");
    box.innerHTML = "";
    for (var i = 1; i <= B.AUX_N; i++) {
      var row = el("div", { "class": "auxrow" });
      var on = el("label", { "class": "chk" });
      on.appendChild(el("input", { type: "checkbox", id: "c_aux" + i + "On" }));
      on.appendChild(document.createTextNode(" 按鈕 " + i));
      row.appendChild(on);
      var nm = el("label", null, "名稱（1～8 字）");
      nm.appendChild(el("input", { type: "text", id: "c_aux" + i + "Name", maxlength: "8" }));
      row.appendChild(nm);
      var pn = el("label", null, "腳位");
      var ps = el("select", { id: "c_aux" + i + "Pin", "data-pins": "1" });
      pn.appendChild(ps);
      row.appendChild(pn);
      var tp = el("label", null, "動作");
      var ts = el("select", { id: "c_aux" + i + "Type" });
      ts.appendChild(el("option", { value: "toggle" }, "按一下切換（車燈）"));
      ts.appendChild(el("option", { value: "hold" }, "按住才 ON（喇叭）"));
      tp.appendChild(ts);
      row.appendChild(tp);
      box.appendChild(row);
    }
  }

  function renderPins() {
    document.querySelectorAll("select[data-pins]").forEach(function (s) {
      s.innerHTML = "";
      B.PINS.forEach(function (n) { s.appendChild(el("option", { value: String(n) }, B.pinLabel(n) + "（GPIO" + n + "）")); });
    });
  }

  // ---------- 表單 ↔ 設定 ----------
  var FIELDS = ["wifiMode", "ssid", "pass", "channel", "hostname", "title", "keyboard",
    "pinPwm", "pinDir", "pinServo", "pinAin2", "forwardDir", "center", "left", "right", "servoMinUs", "servoMaxUs",
    "minSpeed", "deadzone", "gears", "startGear", "timeoutMs", "reversePauseMs", "sketch",
    "ota", "otaIde", "otaPass", "fwVersion", "oled", "oledChip", "pinSda", "pinScl"];
  for (var i = 1; i <= B.AUX_N; i++) ["On", "Name", "Pin", "Type"].forEach(function (k) { FIELDS.push("aux" + i + k); });

  function fillForm() {
    FIELDS.forEach(function (k) {
      var e = $("c_" + k);
      if (!e) return;
      if (e.type === "checkbox") e.checked = !!cfg[k];
      else e.value = cfg[k];
    });
  }

  function bindForm() {
    FIELDS.forEach(function (k) {
      var e = $("c_" + k);
      if (!e) return;
      var ev = e.tagName === "SELECT" || e.type === "checkbox" ? "change" : "input";
      e.addEventListener(ev, function () {
        cfg[k] = e.type === "checkbox" ? e.checked : e.value;
        update();
      });
    });
  }

  // ---------- 遙控頁預覽（延遲一下才重畫，打字時不會一直閃） ----------
  var previewTimer = null, lastPage = "";
  function schedulePreview() {
    clearTimeout(previewTimer);
    previewTimer = setTimeout(function () {
      var page = B.genPage(cfg);
      if (page !== lastPage) { lastPage = page; $("preview").srcdoc = page; }
    }, 250);
  }

  // ---------- 更新畫面 ----------
  var lastCode = "";
  function update() {
    var c = B.norm(cfg);
    document.querySelectorAll("[data-show=analog]").forEach(function (n) { n.hidden = c.mode === "buttons"; });
    document.querySelectorAll("[data-wifi]").forEach(function (n) { n.hidden = n.getAttribute("data-wifi") !== c.wifiMode; });
    $("ssid-label").firstChild.nodeValue = c.wifiMode === "ap" ? "Wi-Fi 名稱（每台車不同）" : "要連的 Wi-Fi 名稱（2.4 GHz）";
    $("pass-label").firstChild.nodeValue = c.wifiMode === "ap" ? "Wi-Fi 密碼（8～63 字）" : "Wi-Fi 密碼（沒有就留空白）";
    for (var i = 1; i <= B.AUX_N; i++) {
      var on = !!cfg["aux" + i + "On"];
      ["Name", "Pin", "Type"].forEach(function (k) { $("c_aux" + i + k).disabled = !on; });
    }
    $("url-note").textContent = B.url(c);
    $("host-label").hidden = !c.useHost;
    $("host-label").firstChild.nodeValue = c.wifiMode === "sta" ? "網址名稱（http://名稱.local）" : "IDE 網路連接埠名稱（每台車不同）";
    document.querySelectorAll("[data-ota]").forEach(function (n) { n.hidden = !c.ota; });
    document.querySelectorAll("[data-oled]").forEach(function (n) { n.hidden = !c.oled; });
    $("ota-url").textContent = B.url(c) + "/update";

    var tb = $("keymap");
    tb.innerHTML = "";
    B.keyMap(cfg).forEach(function (r) {
      var tr = el("tr");
      tr.appendChild(el("td", null, r[0]));
      tr.appendChild(el("td", null, r[1]));
      tb.appendChild(tr);
    });

    var w = B.validate(cfg), st = $("status");
    st.innerHTML = "";
    if (w.length) {
      var box = el("div", { "class": "warnbox", role: "alert" }, "請先修正：");
      var ul = el("ul");
      w.forEach(function (t) { ul.appendChild(el("li", null, t)); });
      box.appendChild(ul);
      st.appendChild(box);
    } else {
      st.appendChild(el("div", { "class": "okbox" }, "設定沒問題，可以複製或下載程式。"));
    }
    $("copy").disabled = $("dl").disabled = w.length > 0;

    lastCode = B.genCode(cfg);
    $("code").textContent = lastCode;
    $("folder-note").textContent = c.sketch;
    schedulePreview();
    save();
  }

  // ---------- 複製／下載／還原 ----------
  $("copy").addEventListener("click", function () {
    var b = this;
    function done() { b.textContent = "已複製"; setTimeout(function () { b.textContent = "複製程式"; }, 1500); }
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(lastCode).then(done, fallback);
    } else fallback();
    function fallback() {
      var t = el("textarea");
      t.value = lastCode; document.body.appendChild(t); t.select();
      try { document.execCommand("copy"); done(); } catch (e) { /* 忽略 */ }
      document.body.removeChild(t);
    }
  });

  $("dl").addEventListener("click", function () {
    var name = B.norm(cfg).sketch + ".ino";
    var url = URL.createObjectURL(new Blob([lastCode], { type: "text/plain;charset=utf-8" }));
    var a = el("a", { href: url, download: name });
    document.body.appendChild(a); a.click(); document.body.removeChild(a);
    setTimeout(function () { URL.revokeObjectURL(url); }, 1000);
  });

  $("reset").addEventListener("click", function () {
    if (!confirm("把所有設定還原成預設值？")) return;
    cfg = Object.assign({}, B.DEFAULT_CFG);
    renderModes(); renderThemes(); fillForm(); update();
  });

  renderModes();
  renderThemes();
  renderAux();
  renderPins();
  fillForm();
  bindForm();
  update();
})();
