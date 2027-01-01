// Ein Hinweis für alles: Elemente mit data-tip zeigen ihn beim Überfahren und beim Fokus.
import { h, clear } from './lib.js';

const el = h('div', { cls: 'tipp', role: 'tooltip', popover: 'manual', id: 'tipp' });
let owner = null, timer = 0, lastHide = 0;

// Kasten neben dem Ziel, immer ganz im Fenster
function place(r, side) {
  const w = el.offsetWidth, t = el.offsetHeight, W = innerWidth, H = innerHeight, gap = 8; let x, y;
  if (side === 'seite') { x = r.right + gap + w < W ? r.right + gap : r.left - gap - w; y = r.top + r.height / 2 - t / 2; }
  else { x = r.left + r.width / 2 - w / 2; y = r.top - gap - t > 4 ? r.top - gap - t : r.bottom + gap; }
  el.style.left = Math.max(6, Math.min(W - w - 6, x)) + 'px'; el.style.top = Math.max(6, Math.min(H - t - 6, y)) + 'px';
}
export function tipAt(target, content, side = 'oben') {
  if (!el.isConnected) document.body.append(el);
  clearTimeout(timer); clear(el, content); owner = target;
  if (!el.matches(':popover-open')) el.showPopover(); place(target.getBoundingClientRect(), side);
}
export function tipOff(target) { if (target && owner !== target) return; clearTimeout(timer); if (owner) lastHide = Date.now(); owner = null; if (el.isConnected && el.matches(':popover-open')) el.hidePopover(); }

const find = e => e.target.closest?.('[data-tip]');
document.addEventListener('pointerover', e => {
  const t = find(e); if (e.pointerType === 'touch') return;
  if (!t) { if (owner?.dataset?.tip) tipOff(); else clearTimeout(timer); return; }
  if (t === owner) return; clearTimeout(timer);
  timer = setTimeout(() => { if (t.isConnected && t.dataset.tip) tipAt(t, t.dataset.tip, t.dataset.tipSeite || 'oben'); }, Date.now() - lastHide < 250 || owner ? 30 : 260);
});
document.addEventListener('focusin', e => { const t = find(e); if (t && t.matches(':focus-visible')) tipAt(t, t.dataset.tip, t.dataset.tipSeite || 'oben'); });
document.addEventListener('focusout', () => tipOff());
document.addEventListener('pointerdown', () => tipOff());
document.addEventListener('keydown', e => { if (e.key === 'Escape') tipOff(); });
addEventListener('blur', () => tipOff());
