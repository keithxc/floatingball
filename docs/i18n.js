/* FloatingBall GitHub Pages — Strict 5-Language i18n Controller (en, zh-TW, ja, ko, de) */
(function () {
  "use strict";

  var SUPPORTED = ["en", "zh-TW", "ja", "ko", "de"];
  var LANG_KEY = "floatingball_lang";

  function getTable(lang) {
    var locales = window.FLOATINGBALL_LOCALES || {};
    return Object.assign({}, locales.en || {}, locales[lang] || {});
  }

  function pickLocale(tag) {
    if (!tag) return "en";
    var low = tag.toLowerCase();
    if (low.indexOf("zh-tw") === 0 || low.indexOf("zh-hant") === 0 || low.indexOf("zh-hk") === 0) return "zh-TW";
    if (low.indexOf("ja") === 0) return "ja";
    if (low.indexOf("ko") === 0) return "ko";
    if (low.indexOf("de") === 0) return "de";
    return "en";
  }

  function applyLang(lang) {
    if (SUPPORTED.indexOf(lang) < 0) lang = "en";
    if (!(window.FLOATINGBALL_LOCALES || {})[lang]) lang = "en";
    document.documentElement.lang = lang;
    var dict = getTable(lang);

    var activeHeroBtn = document.querySelector(".hero-mode-btn.is-active");
    if (activeHeroBtn) {
      var capKey = activeHeroBtn.getAttribute("data-hero-caption-key");
      var heroCaption = document.getElementById("heroCaptionLine");
      var heroImage = document.getElementById("heroImg");
      var heroTrigger = document.getElementById("heroLightboxBtn");
      if (capKey) {
        if (heroCaption) heroCaption.setAttribute("data-i18n", capKey);
        if (heroImage) heroImage.setAttribute("data-i18n-alt", capKey);
        if (heroTrigger) heroTrigger.setAttribute("data-i18n-caption", capKey);
      }
    }

    var nodes = document.querySelectorAll("[data-i18n]");
    for (var i = 0; i < nodes.length; i++) {
      var key = nodes[i].getAttribute("data-i18n");
      var val = dict[key];
      if (!val) continue;
      if (key === "hero.title") {
        nodes[i].textContent = "";
        val.split("\n").forEach(function (line, index) {
          if (index) nodes[i].appendChild(document.createElement("br"));
          nodes[i].appendChild(document.createTextNode(line));
        });
      } else {
        nodes[i].textContent = val;
      }
    }

    var attributes = {
      "aria": "aria-label", "alt": "alt", "title": "title",
      "caption": "data-caption", "hero-alt": "data-hero-alt", "content": "content"
    };
    Object.keys(attributes).forEach(function (name) {
      var binding = "data-i18n-" + name;
      document.querySelectorAll("[" + binding + "]").forEach(function (node) {
        var value = dict[node.getAttribute(binding)];
        if (value) node.setAttribute(attributes[name], value);
      });
    });

    // The narrow table uses CSS labels; keep them aligned with its real headers.
    var matrix = document.querySelector(".parity-table");
    if (matrix) {
      ["arch.thMac", "arch.thLinux", "arch.thWin"].forEach(function (key, index) {
        matrix.style.setProperty("--col-" + (index + 2), JSON.stringify(dict[key]));
      });
    }

    document.querySelectorAll("[data-video-toggle]").forEach(function (btn) {
      var frame = btn.closest(".video-frame");
      var video = frame ? frame.querySelector("video") : null;
      var paused = video ? video.paused : false;
      btn.textContent = paused ? (dict["video.play"] || "Play") : (dict["video.pause"] || "Pause");
      btn.setAttribute("aria-label", paused ? (dict["video.playAria"] || "Play demo video") : (dict["video.pauseAria"] || "Pause demo video"));
    });

    var picker = document.getElementById("langPicker");
    if (picker && picker.value !== lang) picker.value = lang;
  }

  window.FloatingBallI18n = {
    getDict: function () {
      return getTable(document.documentElement.lang || "en");
    },
    applyLang: applyLang
  };

  var savedLang = null;
  try { savedLang = localStorage.getItem(LANG_KEY); } catch (e) {}
  applyLang(SUPPORTED.indexOf(savedLang) >= 0 ? savedLang : pickLocale(navigator.language));

  var langPicker = document.getElementById("langPicker");
  if (langPicker) {
    langPicker.addEventListener("change", function () {
      applyLang(langPicker.value);
      try { localStorage.setItem(LANG_KEY, langPicker.value); } catch (e) {}
    });
  }
})();
