import fs from 'node:fs'
import assert from 'node:assert/strict'
const module = new WebAssembly.Module(
  fs.readFileSync('build/web/simulator.wasm'),
)
assert.deepEqual(WebAssembly.Module.imports(module), [])
export function create(store) {
  const x = new WebAssembly.Instance(module).exports
  x._initialize()
  if (store)
    new Uint8Array(x.memory.buffer, x.sim_flash(), store.length).set(store)
  x.sim_boot(store ? 0 : 1)
  const block = x.sim_block_frames()
  assert.equal(block, 128)
  const state = () =>
    new Uint8Array(x.memory.buffer, x.sim_state(), 225).slice()
  function render(ms) {
    const n = Math.round((ms * 44.1) / block)
    const data = new Float32Array(2 * block * n)
    for (let i = 0; i < n; i++)
      data.set(
        new Float32Array(x.memory.buffer, x.sim_render(), 2 * block),
        i * 2 * block,
      )
    return data
  }
  function tap(id) {
    x.sim_control(0, id, 1)
    x.sim_control(0, id, 0)
  }
  function screen(file) {
    const view = new DataView(x.memory.buffer, x.sim_pixels(), 240 * 240 * 2)
    const buf = Buffer.alloc(240 * 240 * 3)
    for (let i = 0; i < 240 * 240; i++) {
      const v = view.getUint16(2 * i, true)
      buf[3 * i] = Math.round(((v >> 11) * 255) / 31)
      buf[3 * i + 1] = Math.round((((v >> 5) & 63) * 255) / 63)
      buf[3 * i + 2] = Math.round(((v & 31) * 255) / 31)
    }
    fs.writeFileSync(
      file,
      Buffer.concat([Buffer.from('P6\n240 240\n255\n'), buf]),
    )
  }
  return { state, x, render, tap, screen }
}
