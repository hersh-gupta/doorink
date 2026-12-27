// The light and dark switch, search, the menu on phones and the Copy buttons. Everything else works without this.
const root = document.documentElement, device = matchMedia("(prefers-color-scheme:dark)");
const saved = () => { try { return localStorage.getItem("theme"); } catch { return null; } };
let choice = saved();
const theme = () => {
  root.dataset.theme = choice || (device.matches ? "dark" : "light");
  const b = document.querySelector(".theme");
  if (b) b.title = `Switch to ${root.dataset.theme === "dark" ? "light" : "dark"} mode`, b.setAttribute("aria-label", b.title);
};
root.classList.add("js"), theme();  // before anything is drawn, so that it does not flash
device.addEventListener("change", theme);
addEventListener("storage", () => { choice = saved(), theme(); });
addEventListener("DOMContentLoaded", () => {
  const side = document.querySelector("aside"), menu = side.querySelector(".menu"), field = side.querySelector(".search");
  const nav = side.querySelector("nav"), finds = side.querySelector(".results");
  theme();
  side.querySelector(".theme").onclick = () => {
    choice = root.dataset.theme === "dark" ? "light" : "dark";
    try { localStorage.setItem("theme", choice); } catch {}
    theme();
  };
  menu.onclick = () => menu.setAttribute("aria-expanded", side.classList.toggle("open"));

  const plain = (s) => s.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "");
  const search = () => {
    const words = plain(field.value).split(/\s+/).filter(Boolean);
    nav.hidden = words.length > 0;
    finds.replaceChildren();
    if (!words.length) return;
    const found = [];
    for (const [url, page, part, text] of window.WIKI) {
      const title = plain(page + " " + part), all = title + " " + plain(text);
      if (!words.every((w) => all.includes(w))) continue;
      found.push([words.filter((w) => title.includes(w)).length, url, page, part]);
    }
    found.sort((a, b) => b[0] - a[0]);
    if (!found.length) {
      const p = document.createElement("p");
      p.className = "none", p.textContent = "Nothing found. Try another word.";
      return finds.append(p);
    }
    const list = document.createElement("ul");
    list.className = "finds";
    for (const [, url, page, part] of found.slice(0, 12)) {
      const li = document.createElement("li"), a = document.createElement("a"), small = document.createElement("small");
      a.href = url, a.textContent = part || page;
      if (part) small.textContent = page, a.append(small);
      a.onclick = () => { field.value = "", search(), side.classList.remove("open"), menu.setAttribute("aria-expanded", false); };
      li.append(a), list.append(li);
    }
    finds.append(list);
  };
  field.oninput = search;
  field.onkeydown = (e) => {
    if (e.key === "Escape") field.value = "", search();
    if (e.key === "Enter") finds.querySelector("a")?.click();
  };
  addEventListener("keydown", (e) => {
    if (e.key === "/" && !/^(INPUT|TEXTAREA)$/.test(document.activeElement.tagName)) e.preventDefault(), field.focus();
  });

  if (navigator.clipboard) for (const box of document.querySelectorAll(".code[data-copy]")) {
    const b = document.createElement("button");
    b.className = "copy", b.textContent = "Copy";
    b.onclick = async () => {
      await navigator.clipboard.writeText(box.querySelector("code").textContent.trim());
      b.textContent = "Copied", setTimeout(() => (b.textContent = "Copy"), 1500);
    };
    box.append(b);
  }
});
