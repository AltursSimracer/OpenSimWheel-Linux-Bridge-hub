(function () {
  const CURRENT_VER =;
  const API_URL = "https://github.com";

  function parseVer(tag) {
    const m = String(tag || "").replace(/^v/i, "").split(".").map(n => parseInt(n, 10) || 0);
    return [m[0] || 0, m[1] || 0, m[2] || 0];
  }

  function isNewer(a, b) {
    for (let i = 0; i < 3; i++) {
      if (a[i] > b[i]) return true;
      if (a[i] < b[i]) return false;
    }
    return false;
  }

  window.addEventListener("DOMContentLoaded", () => {
    fetch(API_URL, { headers: { Accept: "application/vnd.github+json" } })
      .then(r => (r.ok ? r.json() : null))
      .then(data => {
        if (!data || !data.tag_name) return;
        if (!isNewer(parseVer(data.tag_name), CURRENT_VER)) return;
        const badge = document.createElement("a");
        badge.href = data.html_url || "https://github.com";
        badge.target = "_blank";
        badge.rel = "noopener noreferrer";
        badge.textContent = "AGGIORNA / UPDATE: " + data.tag_name;
        badge.style.cssText = "position:fixed;top:8px;right:14px;z-index:9999;background:#16a34a;color:#fff;padding:5px 11px;border-radius:6px;font:700 12px sans-serif;text-decoration:none;box-shadow:0 2px 8px rgba(0,0,0,0.4);";
        document.body.appendChild(badge);
      })
      .catch(() => {});
  });
})();
