(function () {
  window.addEventListener("DOMContentLoaded", () => {
    const tb = document.querySelector("header .toolbar");
    if (!tb) return;

    const wrap = document.createElement("div");
    wrap.style.cssText = "display:inline-flex;align-items:center;gap:5px;margin-left:6px;padding-left:8px;border-left:1px solid #2b323d;";

    const sel = document.createElement("select");
    sel.id = "oswMonitor7Select";
    sel.title = 'Seleziona Monitor Fisico (7" / 5" / Multi-Schermo)';
    sel.innerHTML = '<option value="-1">Windowed 1024x600 (7")</option>';

    const savedMon = localStorage.getItem("osw_phys_mon_id");
    fetch("/api/monitors")
      .then(r => (r.ok ? r.json() : []))
      .then(list => {
        if (!Array.isArray(list) || !list.length) return;
        sel.innerHTML = "";
        list.forEach(m => {
          const opt = document.createElement("option");
          opt.value = String(m.id);
          opt.textContent = m.id >= 0 ? `#${m.id + 1} ${m.name} (${m.w}x${m.h})` : m.name;
          sel.appendChild(opt);
        });
        if (savedMon !== null && Array.from(sel.options).some(o => o.value === savedMon)) {
          sel.value = savedMon;
        }
      })
      .catch(() => {});

    sel.addEventListener("change", () => localStorage.setItem("osw_phys_mon_id", sel.value));

    const btn = document.createElement("button");
    btn.className = "import-btn";
    btn.textContent = 'APRI SU 7"';
    btn.title = "Apri la dashboard attiva a tutto schermo sul monitor fisico selezionato";
    btn.addEventListener("click", () => {
      const savedSel = document.getElementById("savedDashList");
      const targetDash = savedSel && savedSel.value ? savedSel.value : "livedash_gt3.html";
      fetch(`/api/open_7inch?dash=${encodeURIComponent(targetDash)}&mon=${encodeURIComponent(sel.value)}`)
        .then(r => {
          if (!r.ok) {
            window.open("/" + encodeURIComponent(targetDash), "_blank", "width=1024,height=600,menubar=no,toolbar=no");
          }
        })
        .catch(() => {
          window.open("/" + encodeURIComponent(targetDash), "_blank", "width=1024,height=600,menubar=no,toolbar=no");
        });
    });

    wrap.appendChild(sel);
    wrap.appendChild(btn);
    tb.appendChild(wrap);
  });
})();
