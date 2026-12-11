/* FloatingBall GitHub Pages — Interactive Controller
 * - 2-state OS-reverting color-scheme toggle synchronized across tabs
 * - Scroll-down header auto-hide fallback for browsers without scroll-state queries
 * - Hero 3-mode live switcher
 * - Accessible WAI-ARIA tablists (beforematch find-in-page + scroll-fade fallback)
 * - Lazy-loaded video IntersectionObserver fallback + reduced-motion & Pause/Play controls
 * - Native <dialog closedby="any"> Lightbox with Safari/Firefox exit fallbacks
 * - Native <dialog> scroll-snap mobile drawer with IntersectionObserver + fallbacks
 */
(function () {
  "use strict";

  var THEME_KEY = "floatingball_theme";

  function getDict() {
    return window.FloatingBallI18n ? window.FloatingBallI18n.getDict() : {};
  }

  /* ==================== 1. Color Scheme Toggle ==================== */
  var metaScheme = document.querySelector('meta[name="color-scheme"]');
  var darkMQ = window.matchMedia("(prefers-color-scheme: dark)");

  function getStoredTheme() {
    try {
      var v = localStorage.getItem(THEME_KEY);
      return v === "light" || v === "dark" ? v : null;
    } catch (e) {
      return null;
    }
  }

  function applyTheme(stored) {
    if (metaScheme) metaScheme.content = stored || "light dark";
  }

  var themeBtn = document.getElementById("themeToggle");
  if (themeBtn) {
    themeBtn.addEventListener("click", function () {
      var stored = getStoredTheme();
      var sys = darkMQ.matches ? "dark" : "light";
      var rendered = stored || sys;
      var target = rendered === "dark" ? "light" : "dark";
      if (target === sys) {
        try { localStorage.removeItem(THEME_KEY); } catch (e) {}
        applyTheme(null);
      } else {
        try { localStorage.setItem(THEME_KEY, target); } catch (e) {}
        applyTheme(target);
      }
    });
  }
  window.addEventListener("storage", function (e) {
    if (e.key === THEME_KEY) applyTheme(getStoredTheme());
  });

  /* ==================== 2. Header Auto-Hide Fallback (no scroll-state) ==================== */
  if (!window.CSS || !window.CSS.supports || !window.CSS.supports("container-type", "scroll-state")) {
    var topBar = document.getElementById("topBar");
    var lastY = window.scrollY;
    window.addEventListener("scroll", function () {
      var maxY = Math.max(0, document.documentElement.scrollHeight - window.innerHeight);
      var y = Math.max(0, Math.min(window.scrollY, maxY));
      if (y === lastY || !topBar) return;
      topBar.classList.toggle("is-hidden", y > lastY && y > topBar.offsetHeight);
      lastY = y;
    }, { passive: true });
  }

  /* ==================== 3. Hero Stage Mode Switcher ==================== */
  var heroBtns = document.querySelectorAll(".hero-mode-btn");
  var heroImg = document.getElementById("heroImg");
  var heroSourceWebp = document.getElementById("heroSourceWebp");
  var heroCaptionLine = document.getElementById("heroCaptionLine");
  var heroLightboxBtn = document.getElementById("heroLightboxBtn");

  heroBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      heroBtns.forEach(function (b) { b.classList.toggle("is-active", b === btn); });
      var src = btn.getAttribute("data-hero-src");
      var w = btn.getAttribute("data-hero-w");
      var h = btn.getAttribute("data-hero-h");
      var alt = btn.getAttribute("data-hero-alt") || "";
      var capKey = btn.getAttribute("data-hero-caption-key");
      var dict = getDict();
      var capText = (capKey && dict[capKey]) ? dict[capKey] : alt;

      if (heroSourceWebp && src) heroSourceWebp.setAttribute("srcset", src);
      if (heroImg && src) {
        heroImg.src = src;
        if (w) heroImg.width = Number(w);
        if (h) heroImg.height = Number(h);
        heroImg.alt = capText;
        if (capKey) heroImg.setAttribute("data-i18n-alt", capKey);
      }
      if (heroCaptionLine) {
        heroCaptionLine.textContent = capText;
        if (capKey) heroCaptionLine.setAttribute("data-i18n", capKey);
      }
      if (heroLightboxBtn) {
        heroLightboxBtn.setAttribute("data-caption", capText);
        if (capKey) heroLightboxBtn.setAttribute("data-i18n-caption", capKey);
      }
    });
  });

  /* ==================== 4. Looping Videos: Lazy Fallback, Reduced Motion & Pause/Play ==================== */
  var reducedMotionMQ = window.matchMedia("(prefers-reduced-motion: reduce)");

  function updateVideoButton(video) {
    var frame = video.closest(".video-frame");
    var btn = frame ? frame.querySelector("[data-video-toggle]") : null;
    if (!btn) return;
    var dict = getDict();
    var paused = video.paused;
    btn.textContent = paused ? (dict["video.play"] || "Play") : (dict["video.pause"] || "Pause");
    btn.setAttribute("aria-label", paused ? (dict["video.playAria"] || "Play demo video") : (dict["video.pauseAria"] || "Pause demo video"));
  }

  function syncReducedMotion(prefersReduced) {
    document.querySelectorAll("video.demo-video").forEach(function (video) {
      if (prefersReduced) {
        video.removeAttribute("autoplay");
        video.pause();
      } else if (!video.dataset.userPaused) {
        var panel = video.closest('[role="tabpanel"]');
        if (!panel || !panel.hasAttribute("hidden")) {
          video.play().catch(function () {});
        }
      }
      updateVideoButton(video);
    });
  }

  document.querySelectorAll("[data-video-toggle]").forEach(function (btn) {
    btn.addEventListener("click", function () {
      var frame = btn.closest(".video-frame");
      var video = frame ? frame.querySelector("video") : null;
      if (!video) return;
      if (video.paused) {
        delete video.dataset.userPaused;
        video.play().catch(function () {});
      } else {
        video.dataset.userPaused = "1";
        video.pause();
      }
      updateVideoButton(video);
    });
  });

  document.querySelectorAll("video.demo-video").forEach(function (video) {
    video.addEventListener("play", function () { updateVideoButton(video); });
    video.addEventListener("pause", function () { updateVideoButton(video); });
  });

  // Fallback for browsers without native <video loading="lazy"> (Safari / Firefox)
  if (!Object.prototype.hasOwnProperty.call(HTMLMediaElement.prototype, "loading") && "IntersectionObserver" in window) {
    var lazyVideos = document.querySelectorAll('video[loading="lazy"]');
    var videoObs = new IntersectionObserver(function (entries, observer) {
      entries.forEach(function (entry) {
        if (!entry.isIntersecting) return;
        var v = entry.target;
        if (v.dataset.poster) { v.poster = v.dataset.poster; delete v.dataset.poster; }
        v.preload = "metadata";
        if (!reducedMotionMQ.matches && !v.dataset.userPaused) {
          var panel = v.closest('[role="tabpanel"]');
          if (!panel || !panel.hasAttribute("hidden")) {
            v.play().catch(function () {});
          }
        }
        observer.unobserve(v);
      });
    }, { rootMargin: "220px 0px" });

    lazyVideos.forEach(function (v) {
      if (v.hasAttribute("poster")) {
        v.dataset.poster = v.getAttribute("poster");
        v.removeAttribute("poster");
      }
      v.preload = "none";
      videoObs.observe(v);
    });
  }

  syncReducedMotion(reducedMotionMQ.matches);
  if (reducedMotionMQ.addEventListener) {
    reducedMotionMQ.addEventListener("change", function (e) { syncReducedMotion(e.matches); });
  }

  /* ==================== 5. Accessible Tabs + beforematch + Scroll Fade Fallback ==================== */
  function initTablistFadeFallback(tablist) {
    var supportsScrollTL = !!(window.CSS && window.CSS.supports && window.CSS.supports("animation-timeline", "scroll()"));
    if (supportsScrollTL || !("IntersectionObserver" in window)) return;
    var first = tablist.firstElementChild;
    var last = tablist.lastElementChild;
    if (!first || !last) return;
    var obs = new IntersectionObserver(function (entries) {
      entries.forEach(function (entry) {
        if (entry.target === first) tablist.classList.toggle("more-start", entry.intersectionRatio < 1);
        if (entry.target === last) tablist.classList.toggle("more-end", entry.intersectionRatio < 1);
      });
    }, { root: tablist, threshold: 1, rootMargin: "1px" });
    obs.observe(first);
    obs.observe(last);
  }

  function initTabGroup(root) {
    var tablist = root.querySelector('[role="tablist"], [focusgroup*="tablist"]');
    if (!tablist) return null;
    if (!tablist.hasAttribute("role")) tablist.setAttribute("role", "tablist");
    initTablistFadeFallback(tablist);
    var tabs = Array.prototype.slice.call(tablist.querySelectorAll("button[data-panel]"));
    var panels = tabs.map(function (t) { return document.getElementById(t.getAttribute("data-panel")); });

    function revealTab(tab, allowScroll) {
      if (allowScroll) {
        try { tab.scrollIntoView({ block: "nearest", inline: "nearest", container: "nearest" }); return; } catch (e) {}
      }
      var lr = tablist.getBoundingClientRect();
      var tr = tab.getBoundingClientRect();
      if (tr.left < lr.left + 28) tablist.scrollLeft -= (lr.left + 28 - tr.left);
      else if (tr.right > lr.right - 28) tablist.scrollLeft += (tr.right - lr.right + 28);
    }

    function selectIndex(idx, shouldFocus, shouldScroll) {
      if (idx < 0 || idx >= tabs.length) return;
      tabs.forEach(function (tab, i) {
        var active = i === idx;
        tab.setAttribute("aria-selected", active ? "true" : "false");
        tab.tabIndex = active ? 0 : -1;
        tab.toggleAttribute("focusgroupstart", active);
        var panel = panels[i];
        if (!panel) return;
        if (active) {
          panel.removeAttribute("hidden");
          panel.tabIndex = 0;
          panel.querySelectorAll("video.demo-video").forEach(function (v) {
            if (!reducedMotionMQ.matches && !v.dataset.userPaused) v.play().catch(function () {});
            updateVideoButton(v);
          });
        } else {
          panel.setAttribute("hidden", "until-found");
          panel.removeAttribute("tabindex");
          panel.querySelectorAll("video.demo-video").forEach(function (v) { v.pause(); });
        }
      });
      if (shouldFocus) tabs[idx].focus();
      revealTab(tabs[idx], !!shouldScroll);
    }

    tabs.forEach(function (tab, idx) {
      tab.addEventListener("click", function () { selectIndex(idx, false, true); });
      tab.addEventListener("keydown", function (e) {
        var next = -1;
        if (e.key === "ArrowRight") next = (idx + 1) % tabs.length;
        else if (e.key === "ArrowLeft") next = (idx - 1 + tabs.length) % tabs.length;
        else if (e.key === "Home") next = 0;
        else if (e.key === "End") next = tabs.length - 1;
        if (next >= 0) { e.preventDefault(); selectIndex(next, true, true); }
      });
      if (panels[idx]) {
        panels[idx].addEventListener("beforematch", function () { selectIndex(idx, false, true); });
      }
    });

    return {
      selectById: function (panelId) {
        var idx = tabs.findIndex(function (t) { return t.getAttribute("data-panel") === panelId; });
        if (idx >= 0) selectIndex(idx, false, false);
      }
    };
  }

  var tabGroups = {};
  document.querySelectorAll("[data-tabs]").forEach(function (el) {
    tabGroups[el.getAttribute("data-tabs")] = initTabGroup(el);
  });

  if (tabGroups.install) {
    var plat = (navigator.platform || "").toLowerCase();
    var ua = navigator.userAgent || "";
    if (/linux/i.test(plat) || /linux/i.test(ua)) tabGroups.install.selectById("inst-linux");
    else tabGroups.install.selectById("inst-mac");
  }

  /* ==================== 6. One-Click Copy ==================== */
  document.querySelectorAll("[data-copy], [data-copy-key]").forEach(function (btn) {
    btn.addEventListener("click", function () {
      var dict = getDict();
      var key = btn.getAttribute("data-copy-key");
      var text = (key && dict[key]) ? dict[key] : btn.getAttribute("data-copy");
      if (!text || !navigator.clipboard) return;
      navigator.clipboard.writeText(text).then(function () {
        btn.textContent = getDict()["dl.copied"] || "Copied";
        setTimeout(function () { btn.textContent = getDict()["dl.copy"] || "Copy"; }, 1600);
      }).catch(function () {});
    });
  });

  /* ==================== 7. Native <dialog> Lightbox + Top-Layer Exit Fallback ==================== */
  var lightbox = document.getElementById("lightbox");
  var lbImg = document.getElementById("lightboxImg");
  var lbCap = document.getElementById("lightboxCaption");
  var lbClose = document.getElementById("lightboxClose");

  if (lightbox && lbImg && lbCap) {
    var supportsDisplayTransition;
    function canTransitionDisplay() {
      if (supportsDisplayTransition !== undefined) return supportsDisplayTransition;
      if (!window.CSS || !window.CSS.supports || !window.CSS.supports("transition-behavior", "allow-discrete") || !document.body) {
        return false;
      }
      var probe = document.createElement("div");
      probe.style.cssText = "transition: display 1s allow-discrete !important; display: block;";
      document.body.appendChild(probe);
      getComputedStyle(probe).display;
      probe.style.display = "none";
      supportsDisplayTransition = getComputedStyle(probe).display === "block";
      probe.remove();
      return supportsDisplayTransition;
    }

    function supportsTopLayerExit() {
      return !!(window.CSS && window.CSS.supports && window.CSS.supports("overlay", "auto") && canTransitionDisplay());
    }

    function closeLightbox() {
      if (!lightbox.open) return;
      if (!supportsTopLayerExit()) {
        lightbox.setAttribute("data-closing", "");
        var anims = lightbox.getAnimations ? lightbox.getAnimations({ subtree: true }) : [];
        if (anims.length > 0) {
          Promise.race([
            Promise.allSettled(anims.map(function (a) { return a.finished; })),
            new Promise(function (r) { setTimeout(r, 500); })
          ]).then(function () {
            if (!lightbox.hasAttribute("data-closing")) return;
            lightbox.removeAttribute("data-closing");
            if (lightbox.open) lightbox.close();
          });
          return;
        }
        lightbox.removeAttribute("data-closing");
      }
      lightbox.close();
    }

    lightbox.addEventListener("cancel", function (e) { e.preventDefault(); closeLightbox(); });

    if (!("closedBy" in HTMLDialogElement.prototype)) {
      lightbox.addEventListener("click", function (e) {
        if (e.target !== lightbox) return;
        var r = lightbox.getBoundingClientRect();
        var inside = r.top <= e.clientY && e.clientY <= r.top + r.height && r.left <= e.clientX && e.clientX <= r.left + r.width;
        if (!inside) closeLightbox();
      });
    }

    if (lbClose) lbClose.addEventListener("click", closeLightbox);

    document.querySelectorAll("button.media-trigger").forEach(function (trigger) {
      trigger.addEventListener("click", function () {
        var img = trigger.querySelector("img");
        if (!img) return;
        lbImg.src = img.currentSrc || img.src;
        lbImg.alt = img.alt || "";
        lbCap.textContent = trigger.getAttribute("data-caption") || img.alt || "";
        var altKey = img.getAttribute("data-i18n-alt");
        var captionKey = trigger.getAttribute("data-i18n-caption");
        if (altKey) lbImg.setAttribute("data-i18n-alt", altKey);
        else lbImg.removeAttribute("data-i18n-alt");
        if (captionKey) lbCap.setAttribute("data-i18n", captionKey);
        else lbCap.removeAttribute("data-i18n");
        lightbox.showModal();
      });
    });
  }

  /* ==================== 8. Mobile Swipeable Navigation Drawer (<dialog>) ==================== */
  var drawer = document.getElementById("navDrawer");
  var menuToggle = document.getElementById("menuToggle");
  var drawerClose = document.getElementById("navDrawerClose");

  if (drawer && menuToggle) {
    var scroller = drawer.querySelector(".nav-drawer-scroller");
    var sheet = drawer.querySelector(".nav-drawer-sheet");
    var supportsScrollInit = !!(window.CSS && window.CSS.supports && window.CSS.supports("scroll-initial-target", "nearest"));
    var supportsScrollAnim = !!(window.CSS && window.CSS.supports && window.CSS.supports("animation-timeline", "scroll()"));

    function openDrawer() {
      if (drawer.open) return;
      drawer.showModal();
      if (!supportsScrollInit && scroller) {
        scroller.scrollTo({ left: 0, behavior: "instant" });
        requestAnimationFrame(function () {
          requestAnimationFrame(function () {
            scroller.scrollTo({ left: sheet.offsetWidth, behavior: "auto" });
          });
        });
      } else if (scroller) {
        scroller.scrollTo({ left: sheet.offsetWidth, behavior: "auto" });
      }
    }

    function closeDrawer() {
      if (!drawer.open || !scroller) return;
      scroller.scrollTo({ left: 0, behavior: "auto" });
    }

    if (!supportsScrollAnim && scroller && sheet) {
      scroller.addEventListener("scroll", function () {
        var w = sheet.offsetWidth || 1;
        drawer.style.setProperty("--drawer-backdrop", String(Math.min(1, Math.max(0, scroller.scrollLeft / w))));
      }, { passive: true });
    }

    if ("IntersectionObserver" in window && sheet) {
      var threshold = Math.min(0.05, 1 / Math.max(window.innerWidth, 320));
      var drawerObs = new IntersectionObserver(function (entries) {
        var entry = entries[entries.length - 1];
        if (!drawer.open) return;
        if (entry.intersectionRatio < threshold) {
          drawer.close();
          menuToggle.setAttribute("aria-expanded", "false");
        } else if (entry.intersectionRatio >= 0.99) {
          menuToggle.setAttribute("aria-expanded", "true");
        }
      }, { root: drawer, threshold: [threshold, 1] });
      drawerObs.observe(sheet);
    }

    menuToggle.addEventListener("click", openDrawer);
    if (drawerClose) drawerClose.addEventListener("click", closeDrawer);
    drawer.addEventListener("click", function (e) { if (sheet && !sheet.contains(e.target)) closeDrawer(); });
    drawer.addEventListener("cancel", function (e) {
      if (e.cancelable) { e.preventDefault(); closeDrawer(); }
    });
    drawer.querySelectorAll("a").forEach(function (link) {
      link.addEventListener("click", closeDrawer);
    });
  }
})();
