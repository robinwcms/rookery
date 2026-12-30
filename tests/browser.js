// The web version in a real browser. Needs Node and Playwright: node tests/browser.js [name ...]
const { chromium, devices } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const WEB = path.join(__dirname, '../web'), SHOTS = path.join(__dirname, '../build/shots');
fs.mkdirSync(SHOTS, { recursive: true });
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
let served = 0;
const server = http.createServer((q, r) => {
  const p = path.join(WEB, q.url === '/' ? 'index.html' : path.basename(q.url));
  if (!fs.existsSync(p) || (q.headers.host.startsWith('127') && p.endsWith('.bin'))) { r.writeHead(404); return r.end() }
  served++;
  r.writeHead(200, { 'content-type': MIME[path.extname(p)] || 'application/octet-stream' });
  r.end(fs.readFileSync(p));
});
const assert = (c, m) => { if (!c) throw Error(m) };

async function open(context, host = 'localhost') {
  const p = await context.newPage();
  p.errors = [];
  p.on('pageerror', e => p.errors.push(e.message));
  await p.goto(`http://${host}:${server.address().port}/`);
  return p;
}
async function log(p, re, ms = 20000) {
  for (const t = Date.now(); Date.now() - t < ms;) {
    const l = await p.evaluate(() => window.klog || []), h = l.findLast(x => re.test(x));
    if (h) return h;
    await p.waitForTimeout(40);
  }
  throw Error(`no ${re}; the page says "${await p.textContent('#msg')}"; log: ` +
    (await p.evaluate(() => (window.klog || []).slice(-12))).join(' / '));
}
const ready = async p => { await log(p, /^ready/); await p.waitForTimeout(250) };
async function say(p, s, re) {
  await p.keyboard.type(s, { delay: 8 });
  await p.keyboard.press('Enter');
  return re && log(p, re);
}
const DESK = { viewport: { width: 1280, height: 800 } };

const T = {
  async claude(b) {
    const c = await b.newContext(DESK);
    await c.addInitScript(() => {
      window.claude = { use: async n => n !== 'sample' ? null : async m => {
        const all = m.map(x => x.content).join(''), code = all.match(/<act-(\w+) tool=/)[1];
        return { text: m[m.length - 1].content.includes('<result') ? 'Done \u2014 it\u2019s open. \u65e5'
          : `<act-${code} tool="write_program"><name>hello</name><text>window("Hello", 240, 120)\nlet n = 0\nwhile true { n += 1 clear(0xf2c12e) text(20, 40, "Frame " + n, 0, 3) show() wait(16) }</text></act-${code}>` };
      } };
    });
    const p = await open(c);
    await ready(p);
    await log(p, /is connected/);
    await say(p, 'make me a hello app', /smith\|Claude\|Done - it's open. \?/);
    await log(p, /Some characters in this answer/);
    await p.waitForTimeout(500);
    await p.screenshot({ path: SHOTS + '/web-claude.png' });
    assert(!p.errors.length, p.errors.join());
    return 'a program written and opened, lost characters mentioned';
  },
  async keeps(b) {
    const c = await b.newContext(DESK), p = await open(c);
    await ready(p);
    await say(p, 'make a note called web saying it works', /Saved web.txt/);
    // closing at once must ask first
    let asked = 0;
    p.on('dialog', d => { asked++; d.type() === 'beforeunload' ? d.dismiss() : d.accept() });
    await p.close({ runBeforeUnload: true });
    await p.waitForTimeout(400);
    assert(asked === 1 && !p.isClosed(), 'closed without a warning right after a change');
    await log(p, /scribe\|saved/);
    await p.waitForTimeout(500);
    await p.reload();
    assert(asked === 1, 'still warned after everything was saved');
    await ready(p);
    await say(p, 'read web', /^it works/);
    return 'warns until saved, then survives a reload';
  },
  async tabs(b) {
    const c = await b.newContext(DESK), one = await open(c);
    await ready(one);
    const two = await open(c);
    await two.waitForFunction(() => /already open in another tab/.test(document.getElementById('msg').textContent));
    assert(!await two.evaluate(() => window.klog), 'the second tab started too');
    await one.close();
    await ready(two);
    return 'one at a time, the second takes over';
  },
  async access(b) {
    const c = await b.newContext(DESK), p = await open(c);
    await ready(p);
    await say(p, 'what is 6 * 7', /\|42$/);
    await say(p, 'delete welcome.txt', /^ask\|/);
    const t = await p.textContent('#log');
    assert(/I'm rook/.test(t) && /rook: 42/.test(t), 'the conversation is not in the page: ' + t);
    assert(/Type Delete it, or Keep it/.test(t), 'the question is not explained');
    await p.waitForTimeout(500);
    assert(await p.isHidden('#boot'), 'the loading screen is still there for screen readers');
    await say(p, 'keep it', /Kept welcome/);
    assert(await p.evaluate(() => document.activeElement.id) === 'screen', 'focus');
    await p.keyboard.press('Tab');
    assert(await p.evaluate(() => document.activeElement.id) !== 'screen', 'Tab does not leave the screen');
    const kept = await p.evaluate(() => {
      document.getElementById('screen').focus();
      return ['F5', 'F12', 'l'].map(key => {
        const e = new KeyboardEvent('keydown', { key, ctrlKey: key === 'l', bubbles: true, cancelable: true });
        document.getElementById('screen').dispatchEvent(e);
        return e.defaultPrevented;
      });
    });
    assert(!kept.some(x => x), 'browser shortcuts are swallowed: ' + kept);
    return 'replies readable, Tab leaves, F5 F12 and Ctrl+L reach the browser';
  },
  async layouts(b) {
    const c = await b.newContext(DESK), p = await open(c);
    await ready(p);
    // what a French keyboard sends when the key marked A (where a US keyboard has Q) is pressed, and so on
    await p.evaluate(() => {
      for (const [key, code] of [['a', 'KeyQ'], ['z', 'KeyW'], ['q', 'KeyA'], ['m', 'Semicolon'], ['\u00e9', 'Digit2'], ['@', 'Digit0']])
        for (const n of ['keydown', 'keyup'])
          document.getElementById('screen').dispatchEvent(new KeyboardEvent(n, { key, code, bubbles: true, cancelable: true }));
    });
    await p.keyboard.press('Enter');
    await log(p, /^hear\|azqm\u00e9@$/);
    // a program still gets held keys
    await say(p, 'open breakout', /Opened breakout/);
    await p.waitForTimeout(500);
    const shot = () => p.evaluate(() => document.querySelector('#screen canvas').toDataURL().length);
    await p.keyboard.down('ArrowLeft');
    await p.waitForTimeout(500);
    await p.keyboard.up('ArrowLeft');
    await p.screenshot({ path: SHOTS + '/web-breakout.png' });
    assert(await shot() > 1000, 'no picture');
    // pasting several lines runs nothing
    await p.keyboard.press('Escape');
    await p.evaluate(() => {
      const d = new DataTransfer();
      d.setData('text', 'make a note called p1 saying x\nmake a note called p2 saying y\n');
      document.getElementById('screen').dispatchEvent(new ClipboardEvent('paste', { clipboardData: d, bubbles: true, cancelable: true }));
    });
    await log(p, /joined the 2 lines/);
    assert(!(await p.evaluate(() => klog.join())).includes('Saved p'), 'a paste was run');
    return 'typed characters arrive as typed, a paste waits for Enter';
  },
  async rotate(b) {
    const c = await b.newContext({ ...devices['iPhone 13'] }), p = await open(c);
    await ready(p);
    await p.screenshot({ path: SHOTS + '/web-phone.png' });
    await p.tap('#type');
    await p.locator('#type').pressSequentially('open sketchx', { delay: 15 });
    await p.keyboard.press('Backspace');
    await p.keyboard.press('Enter');
    await log(p, /Opened sketch/);
    const v = p.viewportSize();
    await p.setViewportSize({ width: v.height, height: v.width });
    await log(p, /^resized to/);
    await p.waitForTimeout(700);
    await p.screenshot({ path: SHOTS + '/web-landscape.png' });
    const r = await p.locator('#screen canvas').boundingBox();
    assert(r.width > v.height * .95, `the picture is ${r.width} wide in ${v.height}`);
    return 'phone typing, new layout when turned';
  },
  async erase(b) {
    const c = await b.newContext(DESK), p = await open(c);
    await ready(p);
    await say(p, 'make a note called gone saying x', /Saved gone/);
    await say(p, 'shut down', /Goodbye/);
    await p.waitForSelector('#again:visible');
    await p.click('#again');
    await ready(p);
    await say(p, 'read gone', /gone.txt:/);
    // the choice offered when a disk never starts
    await p.evaluate(() => { for (const id of ['boot', 'fresh', 'backup']) document.getElementById(id).hidden = false; document.getElementById('boot').classList.remove('done') });
    const d = p.waitForEvent('download');
    await p.click('#backup');
    const zip = await (await d).path();
    fs.copyFileSync(zip, path.join(SHOTS, 'backup.zip'));
    const saved = require('child_process').execFileSync('python3', ['-c', 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; d=z.read("rookery-disk.img"); print(len(d), b"RKFS" in d, b"gone.txt" in d)', zip]) + '';
    assert(saved.trim() === '5242880 True True', 'the backup is not whole: ' + saved);
    await p.click('#fresh');
    await p.waitForTimeout(400);
    assert(/can't be undone/.test(await p.textContent('#msg')), 'erased with one click');
    await p.evaluate(() => window.klog = []);
    await p.click('#fresh');
    await p.waitForLoadState();
    await ready(p);
    assert(/fresh/.test(await log(p, /^model/)), 'not erased');
    return 'shut down and start again, backup, second click to erase';
  },
  async picker(b) { // 127.0.0.1 doesn't serve the kernel, like a host that refuses programs
    const c = await b.newContext(DESK), p = await open(c, '127.0.0.1');
    await p.waitForSelector('#pick:visible');
    await p.setInputFiles('#file', path.join(WEB, 'v86-license.txt'));
    await p.waitForFunction(() => /is not a Rookery kernel/.test(document.getElementById('msg').textContent));
    await p.setInputFiles('#file', path.join(WEB, 'rookery.bin'));
    await ready(p);
    await p.waitForTimeout(2500);
    await p.reload();
    await ready(p);
    return 'chosen once, remembered';
  },
};
(async () => {
  await new Promise(r => server.listen(0, r));
  const b = await chromium.launch(), pick = process.argv.slice(2), names = pick.length ? pick : Object.keys(T);
  let bad = 0;
  const run = async n => {
    const t = Date.now();
    try { console.log(`pass  ${n.padEnd(10)} ${((await T[n](b)), (Date.now() - t) / 1000).toFixed(1)}s`) }
    catch (e) { bad++; console.log(`FAIL  ${n}  ${e.message.slice(0, 900)}`) }
  };
  while (names.length) await Promise.all(names.splice(0, 3).map(run));
  console.log(bad ? `${bad} failed` : 'the browser version passed');
  await b.close();
  server.close();
  process.exit(bad ? 1 : 0);
})();
