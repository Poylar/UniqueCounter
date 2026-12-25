// tools/check_lang.js - a small stand-in for tools/plugin_i18n/gen.py --gate (no Python here).
//
//   node tools/check_lang.js Plugins/PowerCounter
//
// Checks, for the plugin's sources (*.cpp, *.h but the generated header) and lang/*.json:
//   * every I18n::Tr / TrF / TrId / Key literal is a key of lang/en.json;
//   * every key of lang/en.json is used;
//   * every other language file has exactly en.json's keys, with the same {placeholders};
//   * no value holds a printf conversion, "###", or leading / trailing / doubled spaces;
//   * each TrF call passes exactly its text's placeholders;
//   * the generated header is current (tools/gen_lang.js --check).
'use strict';
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const dir = process.argv[2];
if (!dir) {
    console.error('usage: node tools/check_lang.js <plugin dir>');
    process.exit(2);
}
const errors = [];
const PLACEHOLDER = /\{([A-Za-z_][A-Za-z0-9_]*)\}/g;
const placeholders = (s) => [...new Set([...s.matchAll(PLACEHOLDER)].map((m) => m[1]))].sort();

function sources(d) {
    const out = [];
    for (const e of fs.readdirSync(d, { withFileTypes: true })) {
        const p = path.join(d, e.name);
        if (e.isDirectory()) { if (e.name !== 'lang') out.push(...sources(p)); }
        else if (/\.(cpp|h)$/.test(e.name) && e.name !== 'lang_en.generated.h') out.push(p);
    }
    return out;
}

const langDir = path.join(dir, 'lang');
const en = JSON.parse(fs.readFileSync(path.join(langDir, 'en.json'), 'utf8'));
const enKeys = new Set(Object.keys(en));

// Values.
for (const file of fs.readdirSync(langDir).filter((f) => f.endsWith('.json'))) {
    const lang = JSON.parse(fs.readFileSync(path.join(langDir, file), 'utf8'));
    const keys = new Set(Object.keys(lang));
    for (const k of enKeys) if (!keys.has(k)) errors.push(`${file}: missing key ${k}`);
    for (const k of keys) if (!enKeys.has(k)) errors.push(`${file}: key ${k} is not in en.json`);
    for (const [k, v] of Object.entries(lang)) {
        if (typeof v !== 'string') { errors.push(`${file}: ${k} is not a string`); continue; }
        if (/%[-+ #0]*\d*(\.\d+)?[dsfiuxXcpgGeEl]/.test(v)) errors.push(`${file}: ${k} holds a printf conversion`);
        if (v.includes('###')) errors.push(`${file}: ${k} holds ###`);
        for (const line of v.split('\n')) {
            if (/^ | $|  /.test(line)) errors.push(`${file}: ${k} has leading, trailing or doubled spaces`);
        }
        if (enKeys.has(k) && placeholders(v).join(',') !== placeholders(en[k]).join(','))
            errors.push(`${file}: ${k} placeholders {${placeholders(v)}} differ from en {${placeholders(en[k])}}`);
    }
}

// Sources.
const used = new Set();
const CALL = /\b(?:I18n::)?(Tr|TrF|TrId|Key)\(\s*"([^"]+)"/g;
for (const file of sources(dir)) {
    const text = fs.readFileSync(file, 'utf8');
    for (const m of text.matchAll(CALL)) {
        const [, fn, key] = m;
        used.add(key);
        if (!enKeys.has(key)) errors.push(`${path.relative(dir, file)}: ${fn}("${key}") is not in en.json`);
        if (fn !== 'TrF' || !enKeys.has(key)) continue;
        // The TrF call's argument list: from the key to the closing parenthesis of the call.
        let depth = 1, i = m.index + m[0].length;
        for (; i < text.length && depth > 0; ++i) {
            if (text[i] === '(') ++depth;
            else if (text[i] === ')') --depth;
        }
        const argText = text.slice(m.index + m[0].length, i);
        const passed = [...new Set([...argText.matchAll(/\{\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,/g)].map((x) => x[1]))].sort();
        if (passed.join(',') !== placeholders(en[key]).join(','))
            errors.push(`${path.relative(dir, file)}: TrF("${key}") passes {${passed}}, the text has {${placeholders(en[key])}}`);
    }
}
for (const k of enKeys) if (!used.has(k)) errors.push(`en.json: key ${k} is never used`);

try {
    execFileSync(process.execPath, [path.join(__dirname, 'gen_lang.js'), dir, '--check'], { stdio: 'pipe' });
} catch (e) {
    errors.push(String(e.stderr || e.message).trim());
}

if (errors.length) {
    for (const e of errors) console.error('ERROR ' + e);
    process.exit(1);
}
console.log(`lang OK: ${enKeys.size} keys, ${used.size} used, ${fs.readdirSync(langDir).filter((f) => f.endsWith('.json')).length} language files`);
