import assert from 'node:assert/strict'
import { create } from './host.mjs'

const { x, state, tap, render } = create()
const button = (id, down) => x.sim_control(0, id, Number(down))
const turn = (id, delta) => x.sim_control(2, id, delta)
const led = (id) => state()[168 + id]
const scene = () => x.sim_preset_position() & 255
function knobs(host) {
  const b = Buffer.from(host.memory.buffer, host.sim_knobs(), 128)
  const field = (i) => b.toString('utf8', 16 * i, 16 * i + 16).split('\0')[0]
  return Object.fromEntries(
    [0, 2, 4, 6].map((i) => [field(i), Number(field(i + 1))]),
  )
}

const FX = 2,
  SEL = 3,
  PLAY = 12,
  PRESETS = 6
tap(7)
const tuning = knobs(x)
button(FX, true)
assert.deepEqual(knobs(x), { Air: 50, Comp: 75, Space: 80, Width: 72 })
const context = x.sim_lcd_context()
for (let k = 0; k < 4; k++) turn(2 + k, k + 1)
const edited = { Air: 51, Comp: 77, Space: 83, Width: 76 }
assert.deepEqual(knobs(x), edited)
button(FX, false)
assert.equal(led(FX), 0)
assert.deepEqual(knobs(x), { ...tuning, Width: 76 })
assert.notEqual(x.sim_lcd_context(), context)
tap(FX)
assert.equal(led(FX), 1)
button(FX, true)
render(420)
button(FX, false)
assert.equal(led(FX), 1)
tap(FX)

tap(11)
const steps = state().slice(20, 28)
button(SEL, true)
turn(4, -5)
assert.equal(knobs(x).Sub, 75)
for (const key of [0, 2, 4, 6]) {
  const before = led(14 + key)
  x.sim_control(1, key, 1)
  x.sim_control(1, key, 0)
  assert.notEqual(led(14 + key), before)
}
button(SEL, false)
assert.deepEqual(state().slice(20, 28), steps)
assert.deepEqual(
  [12, 32, 52, 72].map((i) => state()[i]),
  [1, 1, 1, 0],
)
assert.equal(state()[1], 1)
assert.equal(Math.max(...render(60)), 0)

tap(9)
const stored = new Uint8Array(x.memory.buffer, x.sim_flash(), 536576).slice()
const restored = create(stored)
restored.x.sim_control(0, FX, 1)
assert.deepEqual(knobs(restored.x), edited)
restored.x.sim_control(2, PRESETS, 1)
assert.equal(knobs(restored.x).Air, 52)
restored.x.sim_control(2, PRESETS, 1)
assert.equal(knobs(restored.x).Air, 50)
console.log('PASS FX tap/hold, knob routing, mixer keys, LEDs, per-scene save')

tap(PLAY)
render(500)
turn(PRESETS, 1)
turn(PRESETS, 1)
turn(PRESETS, 1)
render(2000)
assert.equal(scene(), 0)
assert.equal(state()[15], 15)
render(50)
assert.equal(scene(), 3)
assert.equal(state()[15], 0)
assert.equal(state()[18], 76)
assert.equal(state()[14], 1)
turn(PRESETS, -1)
turn(PRESETS, 1)
render(3200)
assert.equal(scene(), 3)
assert.equal(state()[15], 16)
turn(PRESETS, 1)
tap(PLAY)
render(100)
tap(PLAY)
render(3300)
assert.equal(scene(), 3)
console.log('PASS bar-aligned scene launch, new tempo, cancel and stop')

function audition(knob, delta) {
  const host = create()
  host.x.sim_control(0, FX, 1)
  host.x.sim_control(2, knob, delta)
  host.x.sim_control(0, FX, 0)
  host.tap(PLAY)
  return host.render(1800)
}
const reference = audition(2, 0)
for (const [knob, delta] of [[2, -50], [3, -75]]) {
  const dry = audition(knob, delta)
  let diff = 0
  for (let i = 0; i < dry.length; i++) diff += (dry[i] - reference[i]) ** 2
  assert(Math.sqrt(diff / dry.length) > 0.00001)
}
console.log('PASS Air and Comp change the rendered audio')
