import assert from 'node:assert/strict'
import { create } from './host.mjs'

const block = 128
const sampleRate = 44100
const chord = [0, 2, 4, 7, 9, 12]

for (const mode of ['Snowfall', 'Distant', 'chords', 'switch']) {
  const { x, state, tap } = create()
  const distant = mode === 'Distant' || mode === 'chords'
  x.sim_preset(Number(distant))
  x.sim_control(3, 0, 1023) // Master at maximum.
  tap(12)
  const seconds = distant ? 106 : 123
  const last = [0, 0]
  let peak = 0, delta = 0, stop = 0, energy = 0
  for (let b = 0; b < seconds * sampleRate / block; b++) {
    // Layer six live keys over the densest part of Distant.
    if (mode === 'chords' && b >= 17400 && b < 21950) {
      const t = (b - 17400) % 350
      if (t === 0 || t === 250)
        for (const k of chord) x.sim_control(1, k, Number(t === 0))
    }
    if (mode === 'switch') {
      if (b === 10900 || b === 18500) x.sim_preset(1)
      if (b === 15100 || b === 38400) x.sim_preset(0)
    }
    const pcm = new Float32Array(x.memory.buffer, x.sim_render(), block * 2)
    if (!(b % 4) && !state()[14] && !stop) stop = b * block / sampleRate
    for (let i = 0; i < pcm.length; i++) {
      const v = pcm[i]
      energy += v * v
      peak = Math.max(peak, Math.abs(v))
      delta = Math.max(delta, Math.abs(v - last[i & 1]))
      last[i & 1] = v
    }
  }
  assert(energy > 10, mode + ' silent or invalid output')
  assert(peak < 0.9, mode + ' peak ' + peak)
  assert(delta < 0.16, mode + ' step ' + delta)
  if (distant) assert(Math.abs(stop - 32 * 4 * 60 / 76) < 0.025)
  console.log(
    'PASS', mode, 'peak', peak.toFixed(5),
    'maximum adjacent change', delta.toFixed(5), 'stop', stop.toFixed(3),
  )
}
