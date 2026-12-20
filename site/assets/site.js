// SPDX-License-Identifier: BSD-3-Clause
const views = document.querySelectorAll('[data-view]');
const scene = document.querySelector('#scene');
for (const view of views) {
  view.addEventListener('click', () => {
    const name = view.textContent.trim();
    const url = 'assets/' + view.dataset.view + '.png';
    scene.src = url;
    scene.alt = view.dataset.view === 'scene-3' ? 'Aster launcher filtered to Apps with Code selected' : name + ' desktop with the native Welcome window and dock';
    document.querySelector('#zoom').href = document.querySelector('#full').href = url;
    document.querySelector('#caption').textContent = name + ' · Native desktop rendered on the host';
    for (const other of views) other.setAttribute('aria-pressed', String(other === view));
  });
}
const copy = document.querySelector('#copy');
let reset;
copy.addEventListener('click', async () => {
  const commands = document.querySelector('#commands');
  try {
    await navigator.clipboard.writeText(commands.textContent);
    copy.textContent = 'Copied';
  } catch {
    const range = document.createRange();
    range.selectNodeContents(commands);
    getSelection().removeAllRanges();
    getSelection().addRange(range);
    copy.textContent = 'Select and copy';
  }
  clearTimeout(reset);
  reset = setTimeout(() => { copy.textContent = 'Copy commands'; }, 2500);
});

const config = document.querySelector('#config');
const commands = document.querySelector('#commands');
const checkout = commands.textContent.split('\n').slice(0, 2);
const profiles = {
  core: 'MicroPython and native utilities.',
  studio: 'MicroPython, QuickJS and TinyCC. Also install Node.js 22, npm and the port dependencies.',
  developer: 'Studio plus CPython. Also install Node.js 22, npm, Perl and the port dependencies.'
};
function updateBuild() {
  const profile = document.querySelector('#profile').value;
  const uefi = document.querySelector('#firmware').value === 'UEFI';
  const mode = document.querySelector('#mode').value;
  if (!Object.hasOwn(profiles, profile) || !['live', 'check'].includes(mode)) return;
  const firmware = uefi ? ' --uefi --ovmf /usr/share/OVMF' : '';
  commands.textContent = [...checkout, 'bash tools/workshop.sh ' + profile,
    'python3 tools/run.py --media media/workshop-' + profile + ' --lite --' + mode + firmware
  ].join('\n');
  document.querySelector('#explain').textContent = profiles[profile] +
    (uefi ? ' Adjust /usr/share/OVMF to your firmware folder.' : '');
  copy.textContent = 'Copy commands';
}
config.addEventListener('change', updateBuild);
updateBuild();
config.hidden = false;
