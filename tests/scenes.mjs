import assert from 'node:assert/strict'
import { create } from './host.mjs'

const names = ['Snowfall', 'Distant', 'Motif', 'Hush', 'Blue hour', 'Blank']
const name = (x) =>
  Buffer.from(x.memory.buffer, x.sim_project_name(), 12).toString().trim()
const flash = (x) =>
  Buffer.from(new Uint8Array(x.memory.buffer, x.sim_flash(), 536576))
const { x, tap, render } = create()
for (let slot = 0; slot < names.length; slot++) {
  assert.equal(name(x), names[slot])
  assert.equal(x.sim_preset_position() & 255, slot)
  x.sim_control(2, 6, 1)
}
assert.equal(name(x), names[0])
x.sim_control(2, 6, -1)
assert.equal(name(x), names.at(-1))
assert.equal(x.sim_preset(6), -1)
assert.equal(x.sim_preset(1), 0)
assert.equal(name(x), 'Distant')
tap(12)
assert(render(200).some((v) => Math.abs(v) > 0.02))
x.sim_control(2, 6, -2)
render(2700)
assert.equal(name(x), 'Distant')
render(300)
assert.equal(name(x), 'Blank')
tap(12)
render(6000)
new Uint8Array(x.memory.buffer, x.sim_file(), 2).set([0xc0, 1])
assert.equal(x.sim_midi(2), 0)
const reentry = render(20)
// The jump depends on the moment of the switch: 0.0029 to 0.0042 over a dozen.
assert(
  reentry.every((sample) => Math.abs(sample) < 0.005),
  'stale filter transient on return to Distant',
)
assert.equal(name(x), 'Distant')

// From bar 1, OCT- wraps to bar 32. Write its last step without auditioning.
function lastBar(host) {
  host.tap(11)
  host.tap(0)
  assert.equal(host.x.sim_step_first(), 48)
}
lastBar({ x, tap })
assert.equal(x.sim_step(63, 1), 0)
tap(9)
const saved = create(flash(x))
assert.equal(name(saved.x), 'Distant')
lastBar(saved)
assert(saved.state()[27] & 128)
saved.tap(1)
assert.equal(saved.state()[20] & 1, 1)
saved.x.sim_preset(5)
lastBar(saved)
assert.equal(saved.state()[27], 0)

// The two historical layouts ended before FX (5208) and after FX (5220).
// Recreate each header with a valid CRC and a distinct tempo for Motif.
const base = 12 * 4096
for (const length of [5208, 5220]) {
  const old = create()
  old.x.sim_preset(2)
  old.x.sim_control(2, 1, 4)
  old.x.sim_control(0, 2, 1)
  old.x.sim_control(2, 3, 5)
  old.x.sim_control(0, 2, 0)
  old.tap(9)
  const image = flash(old.x)
  const body = image.subarray(base + 16, base + 16 + length)
  image.writeUInt32LE(length, base + 8)
  let crc = -1
  for (const byte of body) {
    crc ^= byte
    for (let bit = 0; bit < 8; bit++)
      crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0)
  }
  image.writeUInt32LE(~crc >>> 0, base + 12)
  image.fill(255, base + 16 + length, base + 8192)
  const migrated = create(image)
  assert.equal(name(migrated.x), 'Motif')
  assert.equal(migrated.state()[18], 99)
  migrated.tap(9)
  const upgraded = flash(migrated.x)
  const second = base + 8192
  assert.equal(upgraded[second + 16 + 5208 + 3], length === 5208 ? 75 : 80)
  assert.deepEqual(upgraded.subarray(second + 16, second + 16 + length), body)
  migrated.x.sim_preset(1)
  migrated.tap(9)
  assert.equal(name(create(flash(migrated.x)).x), 'Distant')
}
console.log('PASS scene order, audible Distant, bar 32, save and both legacy banks')
