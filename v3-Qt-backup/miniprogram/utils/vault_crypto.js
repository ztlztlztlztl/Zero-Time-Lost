/**
 * Pure ES6 end-to-end cryptography for Z.T.L v3 Cloud Vault.
 * Matches desktop PBKDF2-HMAC-SHA256 (600,000 iterations) + AES-256-GCM.
 */

const K_SHA256 = new Uint32Array([
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
]);

const H0_SHA256 = new Uint32Array([
  0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
  0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
]);

function utf8Encode(str) {
  const out = [];
  for (let i = 0; i < str.length; i++) {
    let c = str.charCodeAt(i);
    if (c < 0x80) {
      out.push(c);
    } else if (c < 0x800) {
      out.push(0xc0 | (c >> 6), 0x80 | (c & 0x3f));
    } else if (c >= 0xd800 && c <= 0xdbff && i + 1 < str.length) {
      const c2 = str.charCodeAt(++i);
      const cp = 0x10000 + (((c & 0x3ff) << 10) | (c2 & 0x3ff));
      out.push(0xf0 | (cp >> 18), 0x80 | ((cp >> 12) & 0x3f), 0x80 | ((cp >> 6) & 0x3f), 0x80 | (cp & 0x3f));
    } else {
      out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 0x3f), 0x80 | (c & 0x3f));
    }
  }
  return new Uint8Array(out);
}

function utf8Decode(bytes) {
  let out = '';
  let i = 0;
  while (i < bytes.length) {
    const b0 = bytes[i++];
    if (b0 < 0x80) {
      out += String.fromCharCode(b0);
    } else if ((b0 & 0xe0) === 0xc0) {
      out += String.fromCharCode(((b0 & 0x1f) << 6) | (bytes[i++] & 0x3f));
    } else if ((b0 & 0xf0) === 0xe0) {
      out += String.fromCharCode(((b0 & 0x0f) << 12) | ((bytes[i++] & 0x3f) << 6) | (bytes[i++] & 0x3f));
    } else {
      const cp = ((b0 & 0x07) << 18) | ((bytes[i++] & 0x3f) << 12) | ((bytes[i++] & 0x3f) << 6) | (bytes[i++] & 0x3f);
      const adj = cp - 0x10000;
      out += String.fromCharCode(0xd800 + (adj >> 10), 0xdc00 + (adj & 0x3ff));
    }
  }
  return out;
}

const B64_CHARS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const B64_REV = new Int16Array(256).fill(-1);
for (let i = 0; i < B64_CHARS.length; i++) B64_REV[B64_CHARS.charCodeAt(i)] = i;

function toBase64(bytes) {
  let out = '';
  for (let i = 0; i < bytes.length; i += 3) {
    const a = bytes[i];
    const b = i + 1 < bytes.length ? bytes[i + 1] : 0;
    const c = i + 2 < bytes.length ? bytes[i + 2] : 0;
    const n = (a << 16) | (b << 8) | c;
    out += B64_CHARS[(n >> 18) & 63] + B64_CHARS[(n >> 12) & 63] +
           (i + 1 < bytes.length ? B64_CHARS[(n >> 6) & 63] : '=') +
           (i + 2 < bytes.length ? B64_CHARS[n & 63] : '=');
  }
  return out;
}

function fromBase64(str) {
  const s = (str || '').replace(/\s+/g, '');
  const len = s.length;
  if (!len) return new Uint8Array(0);
  if (len % 4 !== 0) throw new Error('Invalid base64');
  let pad = 0;
  if (s[len - 1] === '=') pad++;
  if (s[len - 2] === '=') pad++;
  const out = new Uint8Array((len / 4) * 3 - pad);
  let p = 0;
  for (let i = 0; i < len; i += 4) {
    const c0 = B64_REV[s.charCodeAt(i)];
    const c1 = B64_REV[s.charCodeAt(i + 1)];
    const c2 = s[i + 2] === '=' ? 0 : B64_REV[s.charCodeAt(i + 2)];
    const c3 = s[i + 3] === '=' ? 0 : B64_REV[s.charCodeAt(i + 3)];
    const n = (c0 << 18) | (c1 << 12) | (c2 << 6) | c3;
    out[p++] = (n >> 16) & 0xff;
    if (s[i + 2] !== '=') out[p++] = (n >> 8) & 0xff;
    if (s[i + 3] !== '=') out[p++] = n & 0xff;
  }
  return out;
}

function randomBytes(length) {
  if (typeof globalThis !== 'undefined' && globalThis.crypto && globalThis.crypto.getRandomValues) {
    const arr = new Uint8Array(length);
    globalThis.crypto.getRandomValues(arr);
    return Promise.resolve(arr);
  }
  if (typeof wx !== 'undefined' && wx.getRandomValues) {
    return new Promise((resolve, reject) => {
      wx.getRandomValues({
        length,
        success: (res) => resolve(new Uint8Array(res.randomValues)),
        fail: reject
      });
    });
  }
  const fallback = new Uint8Array(length);
  for (let i = 0; i < length; i++) fallback[i] = Math.floor(Math.random() * 256);
  return Promise.resolve(fallback);
}

const W_BUF = new Uint32Array(64);
function sha256Compress(state, block, offset) {
  for (let i = 0; i < 16; i++) {
    const j = offset + i * 4;
    W_BUF[i] = (block[j] << 24) | (block[j + 1] << 16) | (block[j + 2] << 8) | block[j + 3];
  }
  for (let i = 16; i < 64; i++) {
    const s0 = ((W_BUF[i - 15] >>> 7) | (W_BUF[i - 15] << 25)) ^
               ((W_BUF[i - 15] >>> 18) | (W_BUF[i - 15] << 14)) ^
               (W_BUF[i - 15] >>> 3);
    const s1 = ((W_BUF[i - 2] >>> 17) | (W_BUF[i - 2] << 15)) ^
               ((W_BUF[i - 2] >>> 19) | (W_BUF[i - 2] << 13)) ^
               (W_BUF[i - 2] >>> 10);
    W_BUF[i] = (W_BUF[i - 16] + s0 + W_BUF[i - 7] + s1) | 0;
  }
  let a = state[0], b = state[1], c = state[2], d = state[3];
  let e = state[4], f = state[5], g = state[6], h = state[7];
  for (let i = 0; i < 64; i++) {
    const S1 = ((e >>> 6) | (e << 26)) ^ ((e >>> 11) | (e << 21)) ^ ((e >>> 25) | (e << 7));
    const ch = (e & f) ^ (~e & g);
    const t1 = (h + S1 + ch + K_SHA256[i] + W_BUF[i]) | 0;
    const S0 = ((a >>> 2) | (a << 30)) ^ ((a >>> 13) | (a << 19)) ^ ((a >>> 22) | (a << 10));
    const maj = (a & b) ^ (a & c) ^ (b & c);
    const t2 = (S0 + maj) | 0;
    h = g; g = f; f = e; e = (d + t1) | 0;
    d = c; c = b; b = a; a = (t1 + t2) | 0;
  }
  state[0] = (state[0] + a) | 0; state[1] = (state[1] + b) | 0;
  state[2] = (state[2] + c) | 0; state[3] = (state[3] + d) | 0;
  state[4] = (state[4] + e) | 0; state[5] = (state[5] + f) | 0;
  state[6] = (state[6] + g) | 0; state[7] = (state[7] + h) | 0;
}

function sha256(bytes) {
  const len = bytes.length;
  const total = ((len + 9 + 63) >> 6) << 6;
  const buf = new Uint8Array(total);
  buf.set(bytes);
  buf[len] = 0x80;
  const bitLen = len * 8;
  buf[total - 4] = (bitLen >>> 24) & 0xff;
  buf[total - 3] = (bitLen >>> 16) & 0xff;
  buf[total - 2] = (bitLen >>> 8) & 0xff;
  buf[total - 1] = bitLen & 0xff;
  const state = new Uint32Array(H0_SHA256);
  for (let i = 0; i < total; i += 64) sha256Compress(state, buf, i);
  const out = new Uint8Array(32);
  for (let i = 0; i < 8; i++) {
    out[i * 4] = (state[i] >>> 24) & 0xff;
    out[i * 4 + 1] = (state[i] >>> 16) & 0xff;
    out[i * 4 + 2] = (state[i] >>> 8) & 0xff;
    out[i * 4 + 3] = state[i] & 0xff;
  }
  return out;
}

function hmacInit(keyBytes) {
  const k = keyBytes.length > 64 ? sha256(keyBytes) : keyBytes;
  const ipad = new Uint8Array(64);
  const opad = new Uint8Array(64);
  for (let i = 0; i < 64; i++) {
    const b = i < k.length ? k[i] : 0;
    ipad[i] = b ^ 0x36;
    opad[i] = b ^ 0x5c;
  }
  const innerState = new Uint32Array(H0_SHA256);
  sha256Compress(innerState, ipad, 0);
  const outerState = new Uint32Array(H0_SHA256);
  sha256Compress(outerState, opad, 0);
  return { innerState, outerState };
}

const HMAC_INNER_BLK = new Uint8Array(64);
const HMAC_OUTER_BLK = new Uint8Array(64);
HMAC_INNER_BLK[32] = 0x80;
HMAC_INNER_BLK[62] = 0x03; // (64 + 32) * 8 = 768 = 0x300
HMAC_OUTER_BLK[32] = 0x80;
HMAC_OUTER_BLK[62] = 0x03;

function hmac32(ctx, words32, outWords) {
  const s1 = new Uint32Array(ctx.innerState);
  for (let i = 0; i < 8; i++) {
    const w = words32[i];
    HMAC_INNER_BLK[i * 4] = (w >>> 24) & 0xff;
    HMAC_INNER_BLK[i * 4 + 1] = (w >>> 16) & 0xff;
    HMAC_INNER_BLK[i * 4 + 2] = (w >>> 8) & 0xff;
    HMAC_INNER_BLK[i * 4 + 3] = w & 0xff;
  }
  sha256Compress(s1, HMAC_INNER_BLK, 0);
  const s2 = new Uint32Array(ctx.outerState);
  for (let i = 0; i < 8; i++) {
    const w = s1[i];
    HMAC_OUTER_BLK[i * 4] = (w >>> 24) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 1] = (w >>> 16) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 2] = (w >>> 8) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 3] = w & 0xff;
  }
  sha256Compress(s2, HMAC_OUTER_BLK, 0);
  for (let i = 0; i < 8; i++) outWords[i] = s2[i];
}

function pbkdf2FirstU(ctx, saltBytes) {
  const msg = new Uint8Array(saltBytes.length + 4);
  msg.set(saltBytes);
  msg[saltBytes.length + 3] = 1;
  const total = ((64 + msg.length + 9 + 63) >> 6) << 6;
  const buf = new Uint8Array(total - 64);
  buf.set(msg);
  buf[msg.length] = 0x80;
  const bitLen = (64 + msg.length) * 8;
  buf[buf.length - 4] = (bitLen >>> 24) & 0xff;
  buf[buf.length - 3] = (bitLen >>> 16) & 0xff;
  buf[buf.length - 2] = (bitLen >>> 8) & 0xff;
  buf[buf.length - 1] = bitLen & 0xff;
  const s1 = new Uint32Array(ctx.innerState);
  for (let i = 0; i < buf.length; i += 64) sha256Compress(s1, buf, i);
  const s2 = new Uint32Array(ctx.outerState);
  for (let i = 0; i < 8; i++) {
    const w = s1[i];
    HMAC_OUTER_BLK[i * 4] = (w >>> 24) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 1] = (w >>> 16) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 2] = (w >>> 8) & 0xff;
    HMAC_OUTER_BLK[i * 4 + 3] = w & 0xff;
  }
  sha256Compress(s2, HMAC_OUTER_BLK, 0);
  return s2;
}

function wordsToBytes32(words) {
  const out = new Uint8Array(32);
  for (let i = 0; i < 8; i++) {
    out[i * 4] = (words[i] >>> 24) & 0xff;
    out[i * 4 + 1] = (words[i] >>> 16) & 0xff;
    out[i * 4 + 2] = (words[i] >>> 8) & 0xff;
    out[i * 4 + 3] = words[i] & 0xff;
  }
  return out;
}

function deriveKeySync(password, saltB64, iterations = 600000) {
  const passBytes = utf8Encode(password);
  const saltBytes = fromBase64(saltB64);
  const ctx = hmacInit(passBytes);
  passBytes.fill(0);
  const u = pbkdf2FirstU(ctx, saltBytes);
  const dk = new Uint32Array(u);
  const next = new Uint32Array(8);
  for (let i = 1; i < iterations; i++) {
    hmac32(ctx, u, next);
    for (let j = 0; j < 8; j++) {
      u[j] = next[j];
      dk[j] ^= next[j];
    }
  }
  return wordsToBytes32(dk);
}

function deriveKeyAsync(password, saltB64, onProgress, iterations = 600000) {
  return new Promise((resolve) => {
    const passBytes = utf8Encode(password);
    const saltBytes = fromBase64(saltB64);
    const ctx = hmacInit(passBytes);
    passBytes.fill(0);
    const u = pbkdf2FirstU(ctx, saltBytes);
    const dk = new Uint32Array(u);
    const next = new Uint32Array(8);
    let i = 1;
    const chunk = 50000;
    function step() {
      const end = Math.min(iterations, i + chunk);
      for (; i < end; i++) {
        hmac32(ctx, u, next);
        for (let j = 0; j < 8; j++) {
          u[j] = next[j];
          dk[j] ^= next[j];
        }
      }
      if (typeof onProgress === 'function') {
        onProgress(Math.min(100, Math.round((i / iterations) * 100)));
      }
      if (i < iterations) {
        setTimeout(step, 0);
      } else {
        resolve(wordsToBytes32(dk));
      }
    }
    setTimeout(step, 0);
  });
}

// AES-256 (FIPS-197)
const SBOX = new Uint8Array([
  0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
  0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
  0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
  0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
  0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
  0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
  0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
  0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
  0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
  0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
  0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
  0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
  0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
  0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
  0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
  0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
]);
const RCON = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40];

function aes256ExpandKey(key) {
  const rk = new Uint8Array(240);
  rk.set(key);
  let bytes = 32, rconIdx = 0;
  const t = new Uint8Array(4);
  while (bytes < 240) {
    t[0] = rk[bytes - 4]; t[1] = rk[bytes - 3]; t[2] = rk[bytes - 2]; t[3] = rk[bytes - 1];
    if (bytes % 32 === 0) {
      const tmp = t[0];
      t[0] = SBOX[t[1]] ^ RCON[rconIdx++];
      t[1] = SBOX[t[2]]; t[2] = SBOX[t[3]]; t[3] = SBOX[tmp];
    } else if (bytes % 32 === 16) {
      t[0] = SBOX[t[0]]; t[1] = SBOX[t[1]]; t[2] = SBOX[t[2]]; t[3] = SBOX[t[3]];
    }
    for (let i = 0; i < 4; i++) {
      rk[bytes] = rk[bytes - 32] ^ t[i];
      bytes++;
    }
  }
  return rk;
}

function xtime(a) { return ((a << 1) ^ ((a & 0x80) ? 0x1b : 0)) & 0xff; }

function aes256EncryptBlock(rk, inp) {
  const s = new Uint8Array(inp);
  for (let i = 0; i < 16; i++) s[i] ^= rk[i];
  for (let r = 1; r <= 14; r++) {
    for (let i = 0; i < 16; i++) s[i] = SBOX[s[i]];
    // ShiftRows
    let tmp = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = tmp;
    tmp = s[2]; s[2] = s[10]; s[10] = tmp; tmp = s[6]; s[6] = s[14]; s[14] = tmp;
    tmp = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = tmp;
    if (r < 14) {
      for (let c = 0; c < 4; c++) {
        const i = c * 4;
        const a0 = s[i], a1 = s[i + 1], a2 = s[i + 2], a3 = s[i + 3];
        const t = a0 ^ a1 ^ a2 ^ a3;
        s[i]     ^= t ^ xtime(a0 ^ a1);
        s[i + 1] ^= t ^ xtime(a1 ^ a2);
        s[i + 2] ^= t ^ xtime(a2 ^ a3);
        s[i + 3] ^= t ^ xtime(a3 ^ a0);
      }
    }
    const off = r * 16;
    for (let i = 0; i < 16; i++) s[i] ^= rk[off + i];
  }
  return s;
}

function gf128Mul(x, y) {
  const z = new Uint8Array(16);
  const v = new Uint8Array(y);
  for (let i = 0; i < 128; i++) {
    if ((x[i >> 3] >> (7 - (i & 7))) & 1) {
      for (let j = 0; j < 16; j++) z[j] ^= v[j];
    }
    const lsb = v[15] & 1;
    for (let j = 15; j > 0; j--) v[j] = (v[j] >>> 1) | ((v[j - 1] & 1) << 7);
    v[0] >>>= 1;
    if (lsb) v[0] ^= 0xe1;
  }
  return z;
}

function ghash(h, cipher) {
  let y = new Uint8Array(16);
  for (let off = 0; off < cipher.length; off += 16) {
    const blk = new Uint8Array(16);
    blk.set(cipher.subarray(off, Math.min(off + 16, cipher.length)));
    for (let i = 0; i < 16; i++) y[i] ^= blk[i];
    y = gf128Mul(y, h);
  }
  const lenBlk = new Uint8Array(16);
  const bitLen = cipher.length * 8;
  lenBlk[12] = (bitLen >>> 24) & 0xff;
  lenBlk[13] = (bitLen >>> 16) & 0xff;
  lenBlk[14] = (bitLen >>> 8) & 0xff;
  lenBlk[15] = bitLen & 0xff;
  for (let i = 0; i < 16; i++) y[i] ^= lenBlk[i];
  return gf128Mul(y, h);
}

function gcmCtr(rk, j0, data) {
  const out = new Uint8Array(data.length);
  const ctr = new Uint8Array(j0);
  for (let off = 0; off < data.length; off += 16) {
    for (let k = 15; k >= 12; k--) {
      ctr[k] = (ctr[k] + 1) & 0xff;
      if (ctr[k] !== 0) break;
    }
    const ks = aes256EncryptBlock(rk, ctr);
    const end = Math.min(16, data.length - off);
    for (let i = 0; i < end; i++) out[off + i] = data[off + i] ^ ks[i];
  }
  return out;
}

function encryptBlock(plainStr, key32, nonce12) {
  if (!key32 || key32.length !== 32) throw new Error('Invalid key');
  if (!nonce12 || nonce12.length !== 12) throw new Error('Invalid nonce');
  const rk = aes256ExpandKey(key32);
  const h = aes256EncryptBlock(rk, new Uint8Array(16));
  const j0 = new Uint8Array(16);
  j0.set(nonce12); j0[15] = 1;
  const plainBytes = utf8Encode(plainStr);
  const cipher = gcmCtr(rk, j0, plainBytes);
  const s = ghash(h, cipher);
  const ej0 = aes256EncryptBlock(rk, j0);
  const tag = new Uint8Array(16);
  for (let i = 0; i < 16; i++) tag[i] = s[i] ^ ej0[i];
  return { nonce: toBase64(nonce12), tag: toBase64(tag), cipher: toBase64(cipher) };
}

function decryptBlock(block, key32) {
  if (!block || !key32 || key32.length !== 32) return null;
  try {
    const nonce = fromBase64(block.nonce);
    const tag = fromBase64(block.tag);
    const cipher = fromBase64(block.cipher);
    if (nonce.length !== 12 || tag.length !== 16) return null;
    const rk = aes256ExpandKey(key32);
    const h = aes256EncryptBlock(rk, new Uint8Array(16));
    const j0 = new Uint8Array(16);
    j0.set(nonce); j0[15] = 1;
    const s = ghash(h, cipher);
    const ej0 = aes256EncryptBlock(rk, j0);
    let diff = 0;
    for (let i = 0; i < 16; i++) diff |= (tag[i] ^ s[i] ^ ej0[i]);
    if (diff !== 0) return null;
    const plain = gcmCtr(rk, j0, cipher);
    return utf8Decode(plain);
  } catch (_) {
    return null;
  }
}

function verifyAndDecodeVault(meta, items, key32) {
  if (!meta || meta.kdf !== 'PBKDF2-SHA256-600000' || !meta.salt || !meta.verifier) {
    throw new Error('云端密库元数据无效');
  }
  const checkStr = decryptBlock(meta.verifier, key32);
  if (!checkStr) return null;
  let checkObj;
  try { checkObj = JSON.parse(checkStr); } catch (_) { return null; }
  if (checkObj.magic !== 'ZTL-VAULT-V3' || checkObj.salt !== meta.salt) return null;
  const decoded = [];
  for (const item of (items || [])) {
    const plainStr = decryptBlock(item.cipher, key32);
    if (!plainStr) throw new Error('密库条目解密失败');
    const obj = JSON.parse(plainStr);
    decoded.push({
      id: item.id,
      title: obj.title || item.title,
      body: obj.body || '',
      createdAt: obj.createdAt || '',
      rev: item.rev
    });
  }
  return decoded;
}

function unlockVaultSync(meta, items, password) {
  const key = deriveKeySync(password, meta.salt);
  const decoded = verifyAndDecodeVault(meta, items, key);
  if (!decoded) {
    key.fill(0);
    return null;
  }
  return { key, items: decoded };
}

async function unlockVaultAsync(meta, items, password, onProgress) {
  const key = await deriveKeyAsync(password, meta.salt, onProgress);
  const decoded = verifyAndDecodeVault(meta, items, key);
  if (!decoded) {
    key.fill(0);
    return null;
  }
  return { key, items: decoded };
}

async function unlockVaultKeyAsync(meta, password, onProgress) {
  const key = await deriveKeyAsync(password, meta.salt, onProgress);
  const verified = verifyAndDecodeVault(meta, [], key);
  if (!verified) {
    key.fill(0);
    return null;
  }
  return key;
}

function decryptVaultItem(item, key) {
  const plainStr = decryptBlock(item.cipher, key);
  if (!plainStr) throw new Error('密库条目解密失败');
  const obj = JSON.parse(plainStr);
  return { id: item.id, title: obj.title || item.title, body: obj.body || '',
    createdAt: obj.createdAt || '', rev: item.rev };
}

function sealVaultItemSync(entry, key32, nonce12) {
  const createdIso = entry.createdAt || new Date().toISOString();
  const plain = JSON.stringify({
    id: entry.id,
    kind: 0,
    title: entry.title,
    body: entry.body || '',
    createdAt: createdIso
  });
  return {
    id: entry.id,
    title: entry.title,
    cipher: encryptBlock(plain, key32, nonce12),
    createdAt: Math.floor(Date.parse(createdIso) / 1000) || Math.floor(Date.now() / 1000)
  };
}

async function sealVaultItemAsync(entry, key32) {
  const nonce = await randomBytes(12);
  return sealVaultItemSync(entry, key32, nonce);
}

async function createVaultMetaAsync(password, onProgress) {
  const saltBytes = await randomBytes(16);
  const saltB64 = toBase64(saltBytes);
  const key = await deriveKeyAsync(password, saltB64, onProgress);
  const nonce = await randomBytes(12);
  const verifier = encryptBlock(JSON.stringify({ magic: 'ZTL-VAULT-V3', salt: saltB64 }), key, nonce);
  return {
    key,
    meta: { kdf: 'PBKDF2-SHA256-600000', salt: saltB64, verifier }
  };
}

module.exports = {
  toBase64,
  fromBase64,
  deriveKeySync,
  deriveKeyAsync,
  encryptBlock,
  decryptBlock,
  unlockVaultSync,
  unlockVaultAsync,
  unlockVaultKeyAsync,
  decryptVaultItem,
  sealVaultItemSync,
  sealVaultItemAsync,
  createVaultMetaAsync
};
