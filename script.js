const routeTabs = [...document.querySelectorAll('[role="tab"][data-route]')];
const routePanels = [...document.querySelectorAll('[data-panel]')];

function activateRoute(name, focus = false) {
  routeTabs.forEach((tab) => {
    const active = tab.dataset.route === name;
    tab.classList.toggle('is-active', active);
    tab.setAttribute('aria-selected', String(active));
    tab.tabIndex = active ? 0 : -1;
    if (active && focus) tab.focus();
  });

  routePanels.forEach((panel) => {
    panel.classList.toggle('is-active', panel.dataset.panel === name);
  });
}

routeTabs.forEach((tab, index) => {
  tab.addEventListener('click', () => activateRoute(tab.dataset.route));
  tab.addEventListener('keydown', (event) => {
    let nextIndex;
    if (event.key === 'ArrowRight' || event.key === 'ArrowDown') nextIndex = (index + 1) % routeTabs.length;
    if (event.key === 'ArrowLeft' || event.key === 'ArrowUp') nextIndex = (index - 1 + routeTabs.length) % routeTabs.length;
    if (event.key === 'Home') nextIndex = 0;
    if (event.key === 'End') nextIndex = routeTabs.length - 1;
    if (nextIndex === undefined) return;
    event.preventDefault();
    activateRoute(routeTabs[nextIndex].dataset.route, true);
  });
});

document.querySelectorAll('[data-open-route]').forEach((link) => {
  link.addEventListener('click', () => activateRoute(link.dataset.openRoute));
});

const worldButtons = [...document.querySelectorAll('[data-world]')];
const worldPreview = document.querySelector('[data-world-preview]');
const worldName = document.querySelector('.world-name');

worldButtons.forEach((button) => {
  button.addEventListener('click', () => {
    worldButtons.forEach((item) => {
      const active = item === button;
      item.classList.toggle('is-active', active);
      item.setAttribute('aria-pressed', String(active));
    });
    worldPreview.dataset.worldPreview = button.dataset.world;
    worldName.textContent = button.dataset.label;
  });
});

const navToggle = document.querySelector('.nav-toggle');
const mainNav = document.querySelector('.main-nav');

function setNavigation(open, returnFocus = false) {
  navToggle.setAttribute('aria-expanded', String(open));
  navToggle.setAttribute('aria-label', open ? 'Close navigation' : 'Open navigation');
  mainNav.classList.toggle('is-open', open);
  if (returnFocus) navToggle.focus();
}

navToggle.addEventListener('click', () => {
  setNavigation(navToggle.getAttribute('aria-expanded') !== 'true');
});

mainNav.querySelectorAll('a').forEach((link) => {
  link.addEventListener('click', () => setNavigation(false));
});

document.addEventListener('keydown', (event) => {
  if (event.key === 'Escape' && navToggle.getAttribute('aria-expanded') === 'true') {
    setNavigation(false, true);
  }
});

document.addEventListener('click', (event) => {
  if (navToggle.getAttribute('aria-expanded') === 'true' && !event.target.closest('.header-inner')) {
    setNavigation(false);
  }
});
