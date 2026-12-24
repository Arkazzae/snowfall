import fs from 'node:fs'
import { createHash } from 'node:crypto'
import assert from 'node:assert/strict'
import { create } from './host.mjs'

const sha = (bytes) => createHash('sha256').update(bytes).digest('hex')
const manifest = JSON.parse(fs.readFileSync('sdk/manifest.json'))
for (const [path, expected] of Object.entries(manifest.files))
  assert.equal(sha(fs.readFileSync(path)), expected, path)
const page = fs.readFileSync('build/preview/index.html', 'utf8')
for (const js of ['I18n', 'WebUpdate', 'Simulator', 'Samples'])
  assert(page.includes(fs.readFileSync('sdk/' + js + '.js', 'utf8')), js)
assert(page.includes('const FM1_PACKAGE = null;'))
assert(
  page.includes(fs.readFileSync('build/web/simulator.wasm').toString('base64')),
)
const peak = (a) => a.reduce((p, x) => Math.max(p, Math.abs(x)), 0)
const flash = (x) =>
  new Uint8Array(x.memory.buffer, x.sim_flash(), 536576).slice()
const { x, state, render, tap } = create()
const lcd = () => sha(new Uint8Array(x.memory.buffer, x.sim_pixels(), 115200))
assert.equal(x.sim_preset_position() & 255, 0)
assert.equal(peak(render(160)), 0)
const start = lcd()
tap(12)
const sample = render(2650)
assert(peak(sample) > 0.01 && peak(sample) < 1)
assert.notEqual(lcd(), start)
assert.equal(state()[14], 1)
assert.equal(state()[15], 16)
tap(2)
assert.equal(state()[170], 1)
tap(2)
tap(12)
render(80)
assert.equal(state()[14], 0)
assert.equal(x.sim_export(), -7)
const fresh = create()
fresh.x.sim_control(2, 1, 7)
assert.equal(fresh.state()[18], 102)
fresh.tap(9)
const stored = flash(fresh.x)
assert.equal(create(stored).state()[18], 102)
fresh.x.sim_control(2, 1, 3)
fresh.tap(9)
const second = flash(fresh.x)
assert.equal(create(second).state()[18], 105)
second[14 * 4096 + 99] ^= 1
assert.equal(create(second).state()[18], 102)
// A project saved by FM1 Open is never overwritten.
for (const magic of ['FMP6', 'FMS5']) {
  const foreign = flash(create().x)
  foreign.set(new TextEncoder().encode(magic), 13 * 4096)
  foreign.fill(0, 13 * 4096 + 8, 13 * 4096 + 20)
  foreign[13 * 4096 + 8] = 13
  const blocked = create(foreign)
  blocked.tap(9)
  assert.deepEqual(flash(blocked.x), foreign)
}
// Code left behind by a larger firmware doesn't block SAVE, and neither does
// a save of our own that was cut short.
const saves = (image) => {
  const next = create(image)
  next.x.sim_control(2, 1, 7)
  const expected = next.state()[18]
  next.tap(9)
  const saved = flash(next.x)
  assert.equal(create(saved).state()[18], expected)
  assert.deepEqual(saved.slice(0, 12 * 4096), image.slice(0, 12 * 4096))
}
const leftover = flash(create().x)
for (let i = 12 * 4096; i < 16 * 4096; i++) leftover[i] = (i * 167 + 13) & 255
saves(leftover)
saves(second)
for (const from of [12 * 4096, 14 * 4096]) {
  const cut = second.slice()
  cut.fill(255, from + 1000, from + 8192)
  saves(cut)
}
const live = create()
live.render(100)
live.x.sim_control(1, 11, 1)
assert(peak(live.render(150)) > 0.02)
live.x.sim_release()
live.x.sim_control(3, 0, 0)
live.render(120)
assert.equal(peak(live.render(90)), 0)
const midi = create()
new Uint8Array(midi.x.memory.buffer, midi.x.sim_file(), 3).set([0x90, 69, 100])
assert.equal(midi.x.sim_midi(3), 0)
assert(peak(midi.render(150)) > 0.02)
assert.equal(midi.x.sim_preset(5), 0)
midi.tap(11)
assert.equal(midi.state()[1], 1)
midi.x.sim_control(1, 0, 1)
midi.x.sim_release()
assert.equal(midi.state()[20] & 1, 1)
console.log(
  'PASS',
  Object.keys(manifest.files).length,
  'SDK checksums, Workbench bundle, LCD, audio, 95 BPM, keys, MIDI, master, sequencer, flash rollback',
)

// Isolate Sub with panel mutes, check actual samples across F -> G -> D.
// Any signal in the stereo effects returns would show up in the difference.
const solo = create()
assert.equal(solo.x.sim_preset(2), 0)
solo.tap(3)
solo.x.sim_control(2, 0, 1)
solo.tap(3)
solo.tap(12)
const low = solo.render(6450)
assert(peak(low) > 0.1 && peak(low) < 1)
for (let i = 0; i < low.length; i += 2) assert.equal(low[i], low[i + 1])
function magnitude(hz, start) {
  let re = 0,
    im = 0
  for (let i = 0; i < 22050; i++) {
    const ph = (2 * Math.PI * hz * i) / 44100
    const a =
      low[2 * (start * 44100 + i)] * (1 - Math.cos((2 * Math.PI * i) / 22050))
    re += a * Math.cos(ph)
    im += a * Math.sin(ph)
  }
  return Math.hypot(re, im)
}
for (const [start, expected, other] of [
  [1, 89.8, 100.8],
  [4, 100.8, 89.8],
  [5.8, 75.5, 100.8],
])
  assert(magnitude(expected, start) > 10 * magnitude(other, start))
solo.tap(12)
solo.render(200)
assert(peak(solo.render(80)) < 0.0005)
console.log('PASS mono sub, F G D pitch changes, no lingering wet tail')
