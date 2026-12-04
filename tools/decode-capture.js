// Decodes a capture CSV: right-pad touch state/position from 0x42/0x45/0x47 reports, mouse totals per device.
// Usage: node decode-capture.js <capture.csv>
const fs = require('fs');
const s16 = (b, o) => b.readInt16LE(o);
const mouse = {}, names = {}; let touch = false, n = 0, byId = {}, last = null;
for (const l of fs.readFileSync(process.argv[2], 'utf8').split(/\r?\n/)) {
  const c = l.split(','); const t = parseFloat(c[0]);
  if (c[1] === 'D') names[c[2]] = c.slice(3).join(',');
  else if (c[1] === 'M') { const m = mouse[c[2]] = mouse[c[2]] || { n: 0, dx: 0, dy: 0 }; m.n++; m.dx += +c[4]; m.dy += +c[5]; }
  else if (c[1] === 'R') {
    const b = Buffer.from(c[3], 'hex'); byId[b[0]] = (byId[b[0]] || 0) + 1; n++;
    if (b[0] === 0x42 || b[0] === 0x45 || b[0] === 0x47) {
      const buttons = b.readUInt32LE(2), on = !!(buttons & 0x200000);
      const rx = s16(b, 24), ry = s16(b, 26), p = b.readUInt16LE(28);
      if (on !== touch) { console.log(t.toFixed(0), on ? 'TOUCH' : 'LIFT', rx, ry, 'pressure', p); touch = on; }
      last = { t, rx, ry };
    }
  }
}
console.log('reports', n, 'by id', byId);
for (const k in mouse) console.log('mouse dev', k, names[k], mouse[k]);
