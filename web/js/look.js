// Aussehen: hell, dunkel oder wie das System, dazu vier oder zwei Kartenfarben.
const dark = matchMedia('(prefers-color-scheme: dark)');
let now = {};
export function applyLook(l) {
  now = l || {};
  const d = now.theme === 'dunkel' || (now.theme !== 'hell' && dark.matches);
  document.documentElement.dataset.theme = d ? 'dunkel' : 'hell';
  document.documentElement.dataset.farben = now.suits === 'zwei' ? 'zwei' : 'vier';
}
dark.addEventListener('change', () => applyLook(now));
