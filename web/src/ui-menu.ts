// Pop-up menus with sections, ticks and submenus (the app's PopupMenu): the pad menu, the groove
// pool and the piano roll's tools.

export interface MenuItem {
  label: string;
  run?: () => void;
  checked?: boolean;
  disabled?: boolean;
  header?: boolean;      // a section title
  separator?: boolean;
  sub?: MenuItem[];
}

let open: HTMLElement[] = [];

export function closeMenus() { open.forEach (m => m.remove()); open = []; }

window.addEventListener ('mousedown', (e) => { if (open.length && !open.some (m => m.contains (e.target as Node))) closeMenus(); }, true);
window.addEventListener ('keydown', (e) => { if (e.key === 'Escape' && open.length) closeMenus(); });

function place (m: HTMLElement, x: number, y: number, flipX?: number) {
  document.body.append (m);
  const r = m.getBoundingClientRect();
  const left = x + r.width > window.innerWidth - 4 ? (flipX ?? window.innerWidth - 4) - r.width : x;
  const top = Math.max (4, Math.min (y, window.innerHeight - 4 - r.height));
  m.style.left = `${Math.max (4, left)}px`; m.style.top = `${top}px`;
}

function build (items: MenuItem[], depth: number): HTMLElement {
  const m = document.createElement ('div');
  m.className = 'menu';
  for (const item of items) {
    if (item.separator) { m.append (Object.assign (document.createElement ('div'), { className: 'sep' })); continue; }
    if (item.header) { m.append (Object.assign (document.createElement ('div'), { className: 'header', textContent: item.label })); continue; }
    const b = document.createElement ('button');
    b.textContent = item.label;
    if (item.checked) b.classList.add ('checked');
    if (item.sub) b.classList.add ('has-sub');
    b.disabled = !!item.disabled || (!item.run && !item.sub);
    b.onmouseenter = () => {
      open.slice (depth + 1).forEach (o => o.remove());
      open = open.slice (0, depth + 1);
      if (item.sub && !b.disabled) {
        const child = build (item.sub, depth + 1);
        open.push (child);
        const r = b.getBoundingClientRect();
        place (child, r.right - 2, r.top - 4, r.left + 2);
      }
    };
    b.onclick = (e) => {
      e.stopPropagation();
      if (item.sub) { b.onmouseenter?.(new MouseEvent ('mouseenter')); return; }
      closeMenus();
      item.run?.();
    };
    m.append (b);
  }
  return m;
}

/** Shows a menu at a point of the window. */
export function showMenu (x: number, y: number, items: MenuItem[]) {
  closeMenus();
  const m = build (items, 0);
  open = [m];
  place (m, x, y);
}

/** A button that opens a menu under it (the items are made when it opens). */
export function menuButton (label: string, title: string, items: () => MenuItem[]): HTMLButtonElement {
  const b = document.createElement ('button');
  b.textContent = label;
  b.title = title;
  b.onclick = (e) => {
    e.stopPropagation();
    const r = b.getBoundingClientRect();
    showMenu (r.left, r.bottom + 2, items());
  };
  return b;
}
