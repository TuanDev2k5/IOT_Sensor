// Offline checks; Google services are mocked. Does not verify deployed permissions or cloud access.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
let properties = {}, missingHtml = false, httpCode = 200;
const logs = [];
const html = fs.readFileSync(path.join(__dirname, 'index.html'), 'utf8');
const source = fs.readFileSync(path.join(__dirname, 'Code.gs'), 'utf8');
const ctx = vm.createContext({
  Logger: {log: text => logs.push(text)},
  PropertiesService: {getScriptProperties: () => ({getProperty: key => properties[key] || null})},
  HtmlService: {createTemplateFromFile: name => {
    assert.equal(name, 'index');
    if (missingHtml) throw new Error('No HTML file named index');
    return {evaluate: () => ({getContent: () => html})};
  }},
  UrlFetchApp: {fetch: () => ({getResponseCode: () => httpCode, getContentText: () => httpCode === 200
    ? JSON.stringify([{id:1, device_id:'kit1', recorded_at:'2026-12-13T00:00:00Z'}]) : 'Access denied'})}
});
vm.runInContext(source, ctx);
assert.equal(ctx.checkDeploymentSetup().ok, false, 'missing Script Properties');
properties = {SUPABASE_URL:'https://example.supabase.co', SUPABASE_KEY:'TEST_KEY_NOT_REAL'};
assert.equal(ctx.checkDeploymentSetup().ok, true, 'valid template and mock HTTP 200');
missingHtml = true;
assert.equal(ctx.checkDeploymentSetup().index_ok, false, 'case-sensitive missing template');
missingHtml = false; httpCode = 401;
assert.equal(ctx.checkDeploymentSetup().ok, false, 'Supabase auth failure');
assert.ok(!logs.join('').includes(properties.SUPABASE_KEY), 'diagnostics do not log key');
for (const script of html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)) {
  if (script[1].trim()) new vm.Script(script[1], {filename:'index.html inline script'});
}
console.log('GAS_OFFLINE_OK: setup diagnostics and JavaScript syntax; deployment not tested');
