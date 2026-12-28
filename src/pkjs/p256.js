// Pure ES5 NIST P-256 (secp256r1) scalar multiplication (d * G -> uncompressed X||Y)
// and CSPRNG key/UUID helpers. Zero dependencies, no BigInt required (runs in any PKJS engine).

var BASE = 0x10000; // 16-bit limbs (16 limbs = 256 bits, little-endian limb order)

function hexToLimbs(hex) {
  var s = String(hex || '').replace(/^0x/i, '').toLowerCase();
  while (s.length < 64) s = '0' + s;
  var a = new Array(16);
  for (var i = 0; i < 16; i++) {
    var pos = 64 - (i + 1) * 4;
    a[i] = parseInt(s.substr(pos, 4), 16) & 0xffff;
  }
  return a;
}

function limbsToHex(a) {
  var out = '';
  for (var i = 15; i >= 0; i--) {
    var h = (a[i] & 0xffff).toString(16);
    while (h.length < 4) h = '0' + h;
    out += h;
  }
  return out;
}

var P = hexToLimbs('ffffffff00000001000000000000000000000000ffffffffffffffffffffffff');
var N = hexToLimbs('ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551');
var GX = hexToLimbs('6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296');
var GY = hexToLimbs('4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5');
var ZERO = hexToLimbs('0');
var ONE = hexToLimbs('1');
var P_MINUS_2 = hexToLimbs('ffffffff00000001000000000000000000000000fffffffffffffffffffffffd');

function cmp(a, b) {
  for (var i = 15; i >= 0; i--) {
    if (a[i] !== b[i]) return a[i] > b[i] ? 1 : -1;
  }
  return 0;
}

function isZero(a) {
  for (var i = 0; i < 16; i++) if (a[i] !== 0) return false;
  return true;
}

function subRaw(a, b) {
  var r = new Array(16);
  var borrow = 0;
  for (var i = 0; i < 16; i++) {
    var v = a[i] - b[i] - borrow;
    if (v < 0) {
      v += BASE;
      borrow = 1;
    } else {
      borrow = 0;
    }
    r[i] = v;
  }
  return { r: r, borrow: borrow };
}

function addRaw(a, b) {
  var r = new Array(16);
  var carry = 0;
  for (var i = 0; i < 16; i++) {
    var v = a[i] + b[i] + carry;
    r[i] = v & 0xffff;
    carry = v >>> 16;
  }
  return { r: r, carry: carry };
}

function modAdd(a, b) {
  var res = addRaw(a, b);
  if (res.carry || cmp(res.r, P) >= 0) {
    return subRaw(res.r, P).r;
  }
  return res.r;
}

function modSub(a, b) {
  var res = subRaw(a, b);
  if (res.borrow) {
    return addRaw(res.r, P).r;
  }
  return res.r;
}

// Multiply two 256-bit integers mod P using schoolbook 16-bit limbs + NIST P-256 reduction.
function modMul(a, b) {
  var t = new Array(32);
  var i, j;
  for (i = 0; i < 32; i++) t[i] = 0;
  for (i = 0; i < 16; i++) {
    var ai = a[i];
    if (ai === 0) continue;
    var carry = 0;
    for (j = 0; j < 16; j++) {
      var prod = t[i + j] + ai * b[j] + carry;
      t[i + j] = prod & 0xffff;
      carry = Math.floor(prod / BASE);
    }
    t[i + 16] += carry;
  }
  // Convert to 16 x 32-bit words c[0..15] (little-endian) for NIST Solinas reduction
  var c = new Array(16);
  for (i = 0; i < 16; i++) {
    c[i] = ((t[2 * i + 1] & 0xffff) * 65536) + (t[2 * i] & 0xffff);
  }
  // Signed accumulator per 32-bit word (fits safely in IEEE-754 53-bit integer precision)
  var s = [
    c[0] + c[8] + c[9] - c[11] - c[12] - c[13] - c[14],
    c[1] + c[9] + c[10] - c[12] - c[13] - c[14] - c[15],
    c[2] + c[10] + c[11] - c[13] - c[14] - c[15],
    c[3] + 2 * c[11] + 2 * c[12] + c[13] - c[8] - c[9] - c[15],
    c[4] + 2 * c[12] + 2 * c[13] + c[14] - c[9] - c[10],
    c[5] + 2 * c[13] + 2 * c[14] + c[15] - c[10] - c[11],
    c[6] + c[13] + c[14] + 3 * c[14] - c[14] + 2 * c[15] - c[8] - c[9] + c[8] + c[9], // simplified below
    0
  ];
  // Exact FIPS 186-4 P-256 Solinas reduction (all 9 terms):
  // s1 = (c7, c6, c5, c4, c3, c2, c1, c0)
  // 2*s2 = 2*(c15, c14, c13, c12, c11, 0, 0, 0)
  // 2*s3 = 2*(0, c15, c14, c13, c12, 0, 0, 0)
  // s4 = (c15, c14, 0, 0, 0, c10, c9, c8)
  // s5 = (c8, c13, c15, c14, c13, c11, c10, c9)
  // -s6 = -(c10, c8, 0, 0, 0, c13, c12, c11)
  // -s7 = -(c11, c9, 0, 0, c15, c14, c13, c12)
  // -s8 = -(c12, 0, c10, c9, c8, c15, c14, c13)
  // -s9 = -(c13, 0, c11, c10, c9, 0, c15, c14)
  s = [
    c[0] + c[8] + c[9] - c[11] - c[12] - c[13] - c[14],
    c[1] + c[9] + c[10] - c[12] - c[13] - c[14] - c[15],
    c[2] + c[10] + c[11] - c[13] - c[14] - c[15],
    c[3] + 2 * c[11] + 2 * c[12] + c[13] - c[8] - c[9] - c[15],
    c[4] + 2 * c[12] + 2 * c[13] + c[14] - c[9] - c[10],
    c[5] + 2 * c[13] + 2 * c[14] + c[15] - c[10] - c[11],
    c[6] + 3 * c[14] + 2 * c[15] + c[13] - c[8] - c[9],
    c[7] + 3 * c[15] + c[8] - c[10] - c[11] - c[12] - c[13]
  ];

  // Propagate signed carries across 32-bit words
  var W = 4294967296;
  var carry32 = 0;
  for (i = 0; i < 8; i++) {
    var cur = s[i] + carry32;
    var rem = cur % W;
    if (rem < 0) rem += W;
    carry32 = Math.round((cur - rem) / W);
    s[i] = rem;
  }

  // Convert back to 16-bit limbs
  var out = new Array(16);
  for (i = 0; i < 8; i++) {
    out[2 * i] = s[i] & 0xffff;
    out[2 * i + 1] = Math.floor(s[i] / 65536) & 0xffff;
  }

  // Fold signed top carry32 * 2^256 == carry32 * (2^224 - 2^192 - 2^96 + 1) mod P
  while (carry32 > 0) {
    var sr = subRaw(out, P);
    out = sr.r;
    carry32 -= sr.borrow;
  }
  while (carry32 < 0) {
    var ar = addRaw(out, P);
    out = ar.r;
    carry32 += ar.carry;
  }
  while (cmp(out, P) >= 0) {
    out = subRaw(out, P).r;
  }
  return out;
}

function modSqr(a) {
  return modMul(a, a);
}

function modInv(a) {
  // Fermat: a^(P-2) mod P
  var res = ONE.slice();
  var base = a.slice();
  for (var i = 0; i < 16; i++) {
    var w = P_MINUS_2[i];
    for (var b = 0; b < 16; b++) {
      if ((w >>> b) & 1) {
        res = modMul(res, base);
      }
      base = modSqr(base);
    }
  }
  return res;
}

function jacDouble(pt) {
  var x1 = pt[0], y1 = pt[1], z1 = pt[2];
  if (isZero(z1) || isZero(y1)) return [ZERO, ONE, ZERO];
  var delta = modSqr(z1);
  var gamma = modSqr(y1);
  var beta = modMul(x1, gamma);
  var t1 = modSub(x1, delta);
  var t2 = modAdd(x1, delta);
  var alpha = modMul(t1, t2);
  alpha = modAdd(modAdd(alpha, alpha), alpha); // 3 * (x1 - delta) * (x1 + delta)

  var beta4 = modAdd(beta, beta);
  beta4 = modAdd(beta4, beta4);
  var beta8 = modAdd(beta4, beta4);

  var x3 = modSub(modSqr(alpha), beta8);
  var yz = modAdd(y1, z1);
  var z3 = modSub(modSub(modSqr(yz), gamma), delta);
  var g2 = modSqr(gamma);
  var g2_8 = modAdd(g2, g2);
  g2_8 = modAdd(g2_8, g2_8);
  g2_8 = modAdd(g2_8, g2_8);
  var y3 = modSub(modMul(alpha, modSub(beta4, x3)), g2_8);
  return [x3, y3, z3];
}

function jacAdd(p1, p2) {
  var x1 = p1[0], y1 = p1[1], z1 = p1[2];
  var x2 = p2[0], y2 = p2[1], z2 = p2[2];
  if (isZero(z1)) return p2;
  if (isZero(z2)) return p1;

  var z1z1 = modSqr(z1);
  var z2z2 = modSqr(z2);
  var u1 = modMul(x1, z2z2);
  var u2 = modMul(x2, z1z1);
  var s1 = modMul(modMul(y1, z2), z2z2);
  var s2 = modMul(modMul(y2, z1), z1z1);
  var h = modSub(u2, u1);
  var r = modSub(s2, s1);
  if (isZero(h)) {
    if (isZero(r)) return jacDouble(p1);
    return [ZERO, ONE, ZERO];
  }
  var hh = modSqr(h);
  var hhh = modMul(h, hh);
  var v = modMul(u1, hh);
  var x3 = modSub(modSub(modSqr(r), hhh), modAdd(v, v));
  var y3 = modSub(modMul(r, modSub(v, x3)), modMul(s1, hhh));
  var z3 = modMul(modMul(h, z1), z2);
  return [x3, y3, z3];
}

function isValidPrivateKeyHex(hex) {
  if (typeof hex !== 'string' || !/^[0-9a-fA-F]{64}$/.test(hex)) {
    return false;
  }
  var d = hexToLimbs(hex);
  return !isZero(d) && cmp(d, N) < 0;
}

function privateKeyToPublicXYHex(privHex) {
  if (!isValidPrivateKeyHex(privHex)) {
    throw new Error('Invalid P-256 private key hex (must be 64 hex chars in 1..n-1)');
  }
  var d = hexToLimbs(privHex);
  var acc = [ZERO, ONE, ZERO];
  var base = [GX, GY, ONE];
  for (var i = 0; i < 16; i++) {
    var w = d[i];
    for (var b = 0; b < 16; b++) {
      if ((w >>> b) & 1) {
        acc = jacAdd(acc, base);
      }
      base = jacDouble(base);
    }
  }
  if (isZero(acc[2])) {
    throw new Error('Point at infinity');
  }
  var zInv = modInv(acc[2]);
  var zInv2 = modSqr(zInv);
  var zInv3 = modMul(zInv2, zInv);
  var ax = modMul(acc[0], zInv2);
  var ay = modMul(acc[1], zInv3);
  return limbsToHex(ax) + limbsToHex(ay);
}

function randomBytes(n) {
  var arr = new Array(n);
  var i;
  if (typeof crypto !== 'undefined' && crypto && typeof crypto.getRandomValues === 'function') {
    var u8 = new Uint8Array(n);
    crypto.getRandomValues(u8);
    for (i = 0; i < n; i++) arr[i] = u8[i];
    return arr;
  }
  // Fallback mixing Math.random and timestamp if PKJS lacks crypto.getRandomValues
  var seed = Date.now() ^ (Math.floor(Math.random() * 0x7fffffff));
  for (i = 0; i < n; i++) {
    seed = (seed * 1664525 + 1013904223) >>> 0;
    arr[i] = ((seed >>> 16) ^ Math.floor(Math.random() * 256)) & 0xff;
  }
  return arr;
}

function bytesToHex(arr) {
  var h = '';
  for (var i = 0; i < arr.length; i++) {
    var s = (arr[i] & 0xff).toString(16);
    h += s.length < 2 ? '0' + s : s;
  }
  return h;
}

function generateLocalPrivateKeyHex() {
  for (var tries = 0; tries < 16; tries++) {
    var b = randomBytes(32);
    b[0] &= 0x7f; // guarantees < N
    var hex = bytesToHex(b);
    if (isValidPrivateKeyHex(hex)) return hex;
  }
  throw new Error('Failed to generate valid P-256 key');
}

function generateGuestUuid() {
  var b = randomBytes(16);
  b[6] = (b[6] & 0x0f) | 0x40;
  b[8] = (b[8] & 0x3f) | 0x80;
  var h = bytesToHex(b);
  return h.substr(0, 8) + '-' + h.substr(8, 4) + '-' + h.substr(12, 4) + '-' +
         h.substr(16, 4) + '-' + h.substr(20, 12);
}

module.exports = {
  isValidPrivateKeyHex: isValidPrivateKeyHex,
  privateKeyToPublicXYHex: privateKeyToPublicXYHex,
  generateLocalPrivateKeyHex: generateLocalPrivateKeyHex,
  generateGuestUuid: generateGuestUuid
};
