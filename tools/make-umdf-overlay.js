// Makes a private, patched copy of the UMDF headers so llvm-mingw's C compiler accepts them (enum forward declaration only).
const fs = require('fs'), path = require('path');
const src = path.join(__dirname, 'wdk/c/Include/wdf/umdf/2.15'), dst = path.join(__dirname, '../build/umdf-overlay');
fs.rmSync(dst, { recursive: true, force: true }); fs.cpSync(src, dst, { recursive: true });
let r = fs.readFileSync(path.join(dst, 'wdfrequest.h'), 'latin1');
const m = r.match(/typedef enum _WDF_REQUEST_TYPE \{[\s\S]*?\} WDF_REQUEST_TYPE;/); if (!m) throw 'enum not found';
fs.writeFileSync(path.join(dst, 'wdfrequest.h'), r.replace(m[0], ''), 'latin1');
let d = fs.readFileSync(path.join(dst, 'wdfdevice.h'), 'latin1');
const f = /typedef enum _WDF_REQUEST_TYPE WDF_REQUEST_TYPE;/; if (!f.test(d)) throw 'forward decl not found';
fs.writeFileSync(path.join(dst, 'wdfdevice.h'), d.replace(f, m[0]), 'latin1');
