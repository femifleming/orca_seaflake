'use strict'

// The original Orca operators must behave exactly like classic Hundred Rabbits
// Orca (the released desktop app), including its defaults for empty inputs:
// C counts to 8, I steps by 1 up to 36, U plays 1 of 8 and Z moves by 1.
// D bangs every 8 frames.
// Two operators differ on purpose: a lowercase c counts its bangs (reading the
// frame clock, a c below a D was always read at the same count and never
// moved), and R can also pick its maximum.

const test = require('node:test')
const assert = require('node:assert')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')

function engine () {
  const sent = []
  const client = {
    io: {
      midi: { push: (...a) => { sent.push(['midi', ...a]) }, pushAbsolute () {}, run () {}, runItem () {}, transpose: () => null, scheduleSequence () {}, updateSequence () {} },
      cc: { stack: { push: m => sent.push(['cc', m]) }, run () {} },
      mono: { push: (...a) => sent.push(['mono', ...a]), run () {} },
      udp: { push () {}, run () {} },
      osc: { push () {}, run () {} }
    },
    commander: { trigger () {} },
    clock: { speed: { value: 120 }, scheduleBurst () {}, cancelBurst () {} }
  }
  const ctx = vm.createContext({ Math, client })
  const dir = path.join(__dirname, '..', 'src', 'core')
  const exportName = { transpose: 'transposeTable', operator: 'Operator', library: 'library', orca: 'Orca' }
  for (const f of ['transpose', 'operator', 'library', 'orca']) {
    vm.runInContext(fs.readFileSync(path.join(dir, f + '.js'), 'utf8') + `\nglobalThis.${exportName[f]} = ${exportName[f]}`, ctx)
  }
  return { ctx, sent }
}

// Runs `frames` frames and returns the grid rows plus anything sent out.
function run (rows, frames = 1) {
  const { ctx, sent } = engine()
  const w = rows[0].length
  const orca = new ctx.Orca(ctx.library)
  orca.load(w, rows.length, rows.join(''), 0)
  const out = []
  for (let i = 0; i < frames; i++) { sent.length = 0; orca.run(); out.push(orca.s.match(new RegExp(`.{${w}}`, 'g'))) }
  return { grids: out, sent: [...sent] }
}
const below = (r, frame = 0) => r.grids[frame][2][2]

const bangs = r => r.grids.map((g, f) => g[2][2] === '*' ? f : -1).filter(f => f >= 0)
const counts = (rows, frames) => run(rows, frames).grids.map(g => g[3][2]).join('')

test('D on its own bangs every 8 frames', () => {
  assert.deepStrictEqual(bangs(run(['.....', '..D..', '.....'], 17)), [0, 8, 16])
})
test('D with only a rate of 2 bangs every 16 frames', () => {
  assert.deepStrictEqual(bangs(run(['.....', '.2D..', '.....'], 17)), [0, 16])
})
test('D with a modulus of 1 bangs every frame, whatever its rate', () => {
  assert.deepStrictEqual(bangs(run(['.....', '.2D1.', '.....'], 4)), [0, 1, 2, 3])
})
test('D with a modulus of 8 bangs every 8 frames', () => {
  assert.deepStrictEqual(bangs(run(['.....', '..D8.', '.....'], 17)), [0, 8, 16])
})
// Each digit is held for the 8 frames until the next bang.
const held = digits => digits.replace(/./g, d => d.repeat(8))

test('a lowercase c below a lone D counts one up on each bang and holds in between', () => {
  assert.strictEqual(counts(['..D..', '.....', '..c..', '.....'], 80), held('0123456701'))
})
test('a lowercase c8 below a lone D counts one up on each bang', () => {
  assert.strictEqual(counts(['..D..', '.....', '..c8.', '.....'], 80), held('0123456701'))
})
test('a lowercase c wraps at its modulus', () => {
  assert.strictEqual(counts(['..D..', '.....', '..c4.', '.....'], 48), held('012301'))
})
test('a lowercase c with a modulus of 0 outputs nothing', () => {
  assert.strictEqual(counts(['..D..', '.....', '..c0.', '.....'], 16), held('..'))
})
test('a lowercase c takes one step per bang whatever its rate', () => {
  assert.strictEqual(counts(['..D..', '.....', '.2c8.', '.....'], 32), held('0123'))
})
test('a lowercase c banged on every frame counts on every frame', () => {
  assert.strictEqual(counts(['..D1.', '.....', '..c..', '.....'], 10), '0123456701')
})
test('a lowercase c without a bang keeps its number', () => {
  assert.strictEqual(counts(['.....', '.....', '..c..', '..5..'], 20), '5'.repeat(20))
})
test('a lowercase c counts on from the number below it', () => {
  assert.strictEqual(counts(['..D..', '.....', '..c..', '..5..'], 24), held('670'))
})
test('an uppercase C with a rate still follows the frame clock', () => {
  assert.strictEqual(counts(['.....', '.....', '.2C4.', '.....'], 10), '0011223300')
})
test('a lowercase u banged on every frame plays its rhythm', () => {
  const r = run(['..D1.', '.....', '.3u8.', '.....'], 8)
  const upper = run(['.....', '.....', '.3U8.', '.....'], 8)
  assert.deepStrictEqual(r.grids.map(g => g[3][2]), upper.grids.map(g => g[3][2]))
  assert.strictEqual(r.grids.filter(g => g[3][2] === '*').length, 3)
})
test('C with an empty modulus counts 0 to 7', () => {
  const r = run(['.....', '..C..', '.....'], 9)
  assert.deepStrictEqual(r.grids.map((g, f) => below(r, f)), ['0', '1', '2', '3', '4', '5', '6', '7', '0'])
})
test('M with an empty side multiplies by 0', () => {
  assert.strictEqual(below(run(['.....', '.3M..', '.....'])), '0')
})
test('I on its own counts up by 1', () => {
  const r = run(['.....', '..I..', '.....'], 3)
  assert.deepStrictEqual([0, 1, 2].map(f => below(r, f)), ['1', '2', '3'])
})
test('I with an empty modulus wraps at 36', () => {
  const r = run(['.....', '..I..', '..y..'], 2)
  assert.deepStrictEqual([0, 1].map(f => below(r, f)), ['z', '0'])
})
test('U on its own bangs 1 of every 8 frames', () => {
  const r = run(['.....', '..U..', '.....'], 16)
  const bangs = r.grids.map((g, f) => g[2][2] === '*' ? f : -1).filter(f => f >= 0)
  assert.deepStrictEqual(bangs, [0, 8])
})
test('Z with an empty rate moves by 1', () => {
  const r = run(['.....', '..Z3.', '.....'], 4)
  assert.deepStrictEqual([0, 1, 2, 3].map(f => below(r, f)), ['1', '2', '3', '3'])
})
test('L with an empty side outputs nothing', () => {
  assert.strictEqual(below(run(['.....', '.5L..', '.....'])), '.')
})
test('R with an empty max picks from min up to 35', () => {
  const seen = new Set()
  for (let i = 0; i < 400; i++) {
    const v = parseInt(below(run(['.....', '.5R..', '.....'])), 36)
    assert.ok(v >= 5 && v <= 35, `got ${v}`)
    seen.add(v)
  }
  assert.ok(seen.size > 20)
})
function picks (row, n = 600) {
  const seen = new Set()
  for (let i = 0; i < n; i++) seen.add(below(run(['.....', row, '.....'])))
  return [...seen].sort().join('')
}
test('R picks its minimum, its maximum and everything between', () => {
  assert.strictEqual(picks('.2R5.'), '2345')
})
test('R works with its ends the other way round', () => {
  assert.strictEqual(picks('.5R2.'), '2345')
})
test('R with an empty min starts at 0', () => {
  assert.strictEqual(picks('..R4.'), '01234')
})
test('R with a max of 0 outputs 0', () => {
  assert.strictEqual(picks('..R0.', 50), '0')
})
test(': with an empty octave is silent', () => {
  assert.deepStrictEqual(run(['D........', '.........', ':0.C.....', '.........']).sent, [])
})
test(': with an empty channel is silent', () => {
  assert.deepStrictEqual(run(['D........', '.........', ':.3C.....', '.........']).sent, [])
})
test(': with all inputs sends a note (velocity f, length 1 by default)', () => {
  assert.deepStrictEqual(run(['D........', '.........', ':03C.....', '.........']).sent, [['midi', 0, 3, 'C', 15, 1]])
})
test('% with an empty octave is silent', () => {
  assert.deepStrictEqual(run(['D........', '.........', '%0.C.....', '.........']).sent, [])
})
test('! with an empty channel is silent', () => {
  assert.deepStrictEqual(run(['D........', '.........', '!.12.....', '.........']).sent, [])
})
test('? with an empty channel is silent', () => {
  assert.deepStrictEqual(run(['D........', '.........', '?.12.....', '.........']).sent, [])
})
