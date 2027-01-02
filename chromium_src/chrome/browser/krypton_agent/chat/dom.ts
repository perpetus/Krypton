// Small helpers to build the page's elements. Text always becomes text nodes.

export function element<K extends keyof HTMLElementTagNameMap>(
    tag: K, className = '', text = ''): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  if (className) {
    node.className = className;
  }
  if (text) {
    node.textContent = text;
  }
  return node;
}

export function button(className: string, label = ''): HTMLButtonElement {
  const node = element('button', className, label);
  node.type = 'button';
  return node;
}

// Gives `parent` exactly `nodes`, in order. Nodes that stay are never moved,
// because a frame that moves loads again.
export function arrange(parent: Element, nodes: readonly Element[]) {
  const wanted = new Set(nodes);
  for (const child of [...parent.children]) {
    if (!wanted.has(child)) {
      child.remove();
    }
  }
  let next = parent.firstElementChild;
  for (const node of nodes) {
    if (node === next) {
      next = next.nextElementSibling;
    } else {
      parent.insertBefore(node, next);
    }
  }
}

// How long something took, such as "1m 12s".
export function duration(milliseconds: number): string {
  const seconds = Math.max(1, Math.round(milliseconds / 1000));
  const minutes = Math.floor(seconds / 60);
  if (!minutes) {
    return `${seconds}s`;
  }
  return minutes < 60 ? `${minutes}m ${seconds % 60}s` :
                        `${Math.floor(minutes / 60)}h ${minutes % 60}m`;
}
