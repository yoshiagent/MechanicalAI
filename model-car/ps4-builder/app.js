/* PS4 遙控程式產生器：頁面互動 */
(function () {
  "use strict";
  var B = window.PS4Builder;
  var KEY = "ps4Builder.v1";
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
      r.addEventListener("change", function () { cfg.mode = k; renderButtons(); update(); });
      var t = el("b", null, m.name);
      t.appendChild(el("span", { "class": "en" }, m.en));
      lab.appendChild(r); lab.appendChild(t); lab.appendChild(el("span", { "class": "d" }, m.desc));
      box.appendChild(lab);
    });
  }

  // ---------- 按鍵選單（目前操控方式佔用的鍵設為不可選） ----------
  function renderButtons() {
    var reserved = B.RESERVED[cfg.mode] || [];
    [["c_btnGearUp", "btnGearUp", true], ["c_btnGearDown", "btnGearDown", true], ["c_btnStop", "btnStop", false]].forEach(function (d) {
      var s = $(d[0]);
      s.innerHTML = "";
      if (d[2]) s.appendChild(el("option", { value: "none" }, "（不使用）"));
      B.BUTTONS.forEach(function (b) {
        var o = el("option", { value: b[0] }, b[1] + (reserved.indexOf(b[0]) >= 0 ? "（開車用）" : ""));
        if (reserved.indexOf(b[0]) >= 0) o.disabled = true;
        s.appendChild(o);
      });
      s.value = cfg[d[1]];
      if (s.value !== cfg[d[1]]) s.value = d[2] ? "none" : "cross";
    });
  }

  function renderPins() {
    ["c_pinPwm", "c_pinDir", "c_pinServo", "c_pinAin2", "c_pinSda", "c_pinScl"].forEach(function (id) {
      var s = $(id);
      s.innerHTML = "";
      B.PINS.forEach(function (n) { s.appendChild(el("option", { value: String(n) }, B.pinLabel(n) + "（GPIO" + n + "）")); });
    });
  }

  // ---------- 表單 ↔ 設定 ----------
  var FIELDS = ["mac", "pinPwm", "pinDir", "pinServo", "pinAin2", "forwardDir", "center", "left", "right", "servoMinUs", "servoMaxUs",
    "minSpeed", "deadzone", "gears", "startGear", "timeoutMs", "reversePauseMs", "btnGearUp", "btnGearDown", "btnStop",
    "lockFlash", "rumbleConnect", "rumbleGear", "rumbleStop", "rumblePower", "rumbleMs", "ota", "otaIde", "ssid", "pass", "channel", "hostname", "otaPass", "fwVersion", "oled", "oledChip", "pinSda", "pinScl", "sketch"];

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

  // ---------- 更新畫面 ----------
  var lastCode = "";
  function update() {
    var c = B.norm(cfg);
    // 十字鍵模式隱藏最低速度、死區
    document.querySelectorAll("[data-oled]").forEach(function (n) { n.hidden = !c.oled; });  // OLED：沒勾就隱藏
    // 無線更新：沒勾就隱藏相關欄位；IDE 名稱只在允許 IDE 上傳時顯示
    document.querySelectorAll("[data-ota]").forEach(function (n) { n.hidden = !c.ota || (n.hasAttribute("data-ide") && !c.otaIde); });
    document.querySelectorAll("[data-show=stick]").forEach(function (n) { n.hidden = c.mode === "dpad"; });
    // 換檔相關欄位：只有一個檔位時停用
    ["c_btnGearUp", "c_btnGearDown", "c_rumbleGear"].forEach(function (id) { $(id).disabled = !c.hasGears; });
    var anyR = cfg.rumbleConnect || cfg.rumbleGear || cfg.rumbleStop;
    $("c_rumblePower").disabled = !anyR; $("c_rumbleMs").disabled = !anyR;

    // 燈條顏色預覽
    var gc = $("gear-colors");
    gc.innerHTML = "";
    B.gearColors(c.gearList.length).slice(0, c.gearList.length).forEach(function (col, i) {
      var s = el("span", { "class": "chip" });
      s.appendChild(el("i", { "class": "dot", style: "background:" + col.css }));
      s.appendChild(document.createTextNode((c.gearList.length > 1 ? (i + 1) + " 檔 " : "") + col.name));
      gc.appendChild(s);
    });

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
    renderModes(); renderButtons(); fillForm(); update();
  });

  renderModes();
  renderPins();
  renderButtons();
  fillForm();
  bindForm();
  update();
})();
