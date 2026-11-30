/* FloatingBall GitHub Pages — Strict 5-Language i18n Controller (en, zh-TW, ja, ko, de) */
(function () {
  "use strict";

  var SUPPORTED = ["en", "zh-TW", "ja", "ko", "de"];
  var LANG_KEY = "floatingball_lang";

  function getTable(lang) {
    var locales = window.FLOATINGBALL_LOCALES || {};
    return locales[lang] || locales.en || {};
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
    document.documentElement.lang = lang;
    var dict = getTable(lang);

    var nodes = document.querySelectorAll("[data-i18n]");
    for (var i = 0; i < nodes.length; i++) {
      var key = nodes[i].getAttribute("data-i18n");
      var val = dict[key];
      if (!val) continue;
      if (key === "hero.title") {
        nodes[i].innerHTML = val.replace(/\n/g, "<br />");
      } else {
        nodes[i].textContent = val;
      }
    }

    var ariaNodes = document.querySelectorAll("[data-i18n-aria]");
    for (var j = 0; j < ariaNodes.length; j++) {
      var ariaKey = ariaNodes[j].getAttribute("data-i18n-aria");
      if (dict[ariaKey]) ariaNodes[j].setAttribute("aria-label", dict[ariaKey]);
    }

    var activeHeroBtn = document.querySelector(".hero-mode-btn.is-active");
    if (activeHeroBtn) {
      var capKey = activeHeroBtn.getAttribute("data-hero-caption-key");
      var capText = capKey && dict[capKey] ? dict[capKey] : "";
      var capEl = document.getElementById("heroCaptionLine");
      var lbBtn = document.getElementById("heroLightboxBtn");
      if (capEl && capText) capEl.textContent = capText;
      if (lbBtn && capText) lbBtn.setAttribute("data-caption", capText);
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
