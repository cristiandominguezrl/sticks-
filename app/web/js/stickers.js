// The "Audio reactive!" sticker: die-cut paper edge, misregistered print plates, halftone dots
// and condensed lettering, like a sticker from an 80's TV commercial. Pure SVG, built once.

const FONT = `font-family="'Helvetica Neue', 'Arial Narrow', Arial, sans-serif" font-stretch="condensed" font-weight="900"`;

function scallopPath(r, amp, lobes) {
  let d = '';
  for (let i = 0; i <= 240; i++) {
    const a = (i / 240) * Math.PI * 2;
    const rr = r + amp * Math.cos(a * lobes);
    d += `${i ? 'L' : 'M'}${(Math.cos(a) * rr).toFixed(1)},${(Math.sin(a) * rr).toFixed(1)}`;
  }
  return d + 'Z';
}

function grain(id) {
  return `<filter id="${id}" x="-10%" y="-10%" width="120%" height="120%">
    <feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="2" seed="7" result="n"/>
    <feColorMatrix in="n" type="matrix" values="0 0 0 0 1  0 0 0 0 0.97  0 0 0 0 0.9  0 0 0 -7 2.2" result="spots"/>
    <feComposite in="spots" in2="SourceGraphic" operator="in" result="wear"/>
    <feMerge><feMergeNode in="SourceGraphic"/><feMergeNode in="wear"/></feMerge>
  </filter>`;
}

export function audioSticker() {
  const outer = scallopPath(108, 4.5, 26);
  const mid = scallopPath(99, 4, 26);
  const bars = [16, 30, 44, 26, 38, 20, 12].map((h, i) =>
    `<rect x="${-31 + i * 9}" y="${-36 - h}" width="6" height="${h}" rx="1"/>`).join('');
  const stars = Array.from({ length: 16 }, (_, i) => {
    const a = (i / 16) * Math.PI * 2;
    return `<circle cx="${(Math.cos(a) * 84).toFixed(1)}" cy="${(Math.sin(a) * 84).toFixed(1)}" r="3"/>`;
  }).join('');
  return `<svg viewBox="-125 -125 250 250" role="img" aria-label="Audio reactive!">
  <defs>
    <pattern id="ht-au" width="6.5" height="6.5" patternUnits="userSpaceOnUse" patternTransform="rotate(-15)">
      <circle cx="3.25" cy="3.25" r="1.7" fill="#7a00ff"/>
    </pattern>
    <radialGradient id="htm-au" r="0.6"><stop offset="0.35" stop-color="#000"/><stop offset="1" stop-color="#fff"/></radialGradient>
    <mask id="m-au"><circle r="76" fill="url(#htm-au)"/></mask>
    ${grain('g-au')}
  </defs>
  <path d="${outer}" fill="rgba(0,0,0,.6)" transform="translate(4 7)"/>
  <g filter="url(#g-au)">
    <path d="${outer}" fill="#f6f1e4"/>
    <path d="${mid}" fill="#00c8ff"/>
    <g fill="#ffe100">${stars}</g>
    <circle r="74" fill="#ff7a00" transform="translate(3 2.5)"/>
    <circle r="74" fill="#ff2d95"/>
    <rect x="-80" y="-80" width="160" height="160" fill="url(#ht-au)" mask="url(#m-au)" opacity=".55"/>
    <g fill="#ffe100">${bars}</g>
    <g ${FONT} text-anchor="middle" transform="rotate(-4)">
      <g fill="#1a0a5e" transform="translate(2.5 2.5)">
        <text y="10" font-size="50" letter-spacing="-1">AUDIO</text>
        <text y="46" font-size="33" letter-spacing="0">REACTIVE!</text>
      </g>
      <g fill="#fff">
        <text y="10" font-size="50" letter-spacing="-1">AUDIO</text>
        <text y="46" font-size="33" letter-spacing="0">REACTIVE!</text>
      </g>
    </g>
  </g>
</svg>`;
}
