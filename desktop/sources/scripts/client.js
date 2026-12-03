'use strict'

/* global library */
/* global Acels */
/* global Source */
/* global History */
/* global Orca */
/* global IO */
/* global Cursor */
/* global Commander */
/* global Clock */
/* global Theme */
/* global Song */
/* global Settings */

function Client () {
  this.version = 178
  this.library = library

  this.theme = new Theme(this)
  this.acels = new Acels(this)
  this.source = new Source(this)
  this.history = new History(this)

  this.orca = new Orca(this.library)
  this.io = new IO(this)
  this.cursor = new Cursor(this)
  this.commander = new Commander(this)
  this.clock = new Clock(this)
  this.song = new Song(this)
  this.settings = new Settings(this)

  // Settings
  this.scale = window.devicePixelRatio
  this.grid = { w: 8, h: 8 }
  this.tile = {
    w: +localStorage.getItem('tilew') || 10,
    h: +localStorage.getItem('tileh') || 15
  }
  this.guide = false

  this.el = document.createElement('canvas')
  this.context = this.el.getContext('2d')

  // The Luftlinie look: a typed title with the tempo in a pill above the grid, a measuring frame
  // (dotted, eight handles, a tag) gliding to the selection, and footer values that flap when they change.
  this.header = document.createElement('div')
  this.header.id = 'header'
  this.header.innerHTML = '<span class="title"><span data-t></span><i data-c></i><small data-s></small></span><span class="pill" data-p></span>'
  this.typed = { text: 'Orca Seaflake', t0: 0 }
  this.glide = null
  this.flaps = {}
  this.redraw = false

  this.install = (host) => {
    host.appendChild(this.header)
    host.appendChild(this.el)
    this.theme.install(host)
    this.settings.install(host)
    this.theme.onLoad = () => { if (this.isStarted) { this.settings.apply() } }

    // Black, warm ink, one orange (the Luftlinie palette). Older installs move to it once.
    this.theme.default = { background: '#000000', f_high: '#e9e5dc', f_med: '#8e8982', f_low: '#4a4743', f_inv: '#131311', b_high: '#e9e5dc', b_med: '#f2a71d', b_low: '#1e1d1b', b_inv: '#f2a71d' }
    if (!localStorage.getItem('look')) { localStorage.removeItem('theme'); localStorage.setItem('look', 'luftlinie') }

    this.acels.set('File', 'New', 'CmdOrCtrl+N', () => { this.reset() })
    this.acels.set('File', 'Open', 'CmdOrCtrl+O', () => { this.source.open('orca', this.whenOpen, true) })
    this.acels.set('File', 'Import Modules', 'CmdOrCtrl+L', () => { this.source.load('orca') })
    this.acels.set('File', 'Export', 'CmdOrCtrl+S', () => { this.source.write('orca', 'orca', `${this.orca}`, 'text/plain') })
    this.acels.set('File', 'Export Selection', 'CmdOrCtrl+Shift+S', () => { this.source.write('orca', 'orca', `${this.cursor.selection()}`, 'text/plain') })

    this.acels.set('Edit', 'Undo', 'CmdOrCtrl+Z', () => { this.history.undo() })
    this.acels.set('Edit', 'Redo', 'CmdOrCtrl+Shift+Z', () => { this.history.redo() })
    this.acels.add('Edit', 'cut')
    this.acels.add('Edit', 'copy')
    this.acels.add('Edit', 'paste')
    this.acels.set('Edit', 'Select All', 'CmdOrCtrl+A', () => { this.cursor.selectAll() })
    this.acels.set('Edit', 'Erase Selection', 'Backspace', () => { if (this.cursor.ins) { this.cursor.erase(); this.cursor.move(-1, 0) } else { this[this.commander.isActive ? 'commander' : 'cursor'].erase() } })
    this.acels.set('Edit', 'Uppercase', 'CmdOrCtrl+Shift+U', () => { this.cursor.toUpperCase() })
    this.acels.set('Edit', 'Lowercase', 'CmdOrCtrl+Shift+L', () => { this.cursor.toLowerCase() })
    this.acels.set('Edit', 'Drag North', 'Alt+ArrowUp', () => { this.cursor.drag(0, 1) })
    this.acels.set('Edit', 'Drag East', 'Alt+ArrowRight', () => { this.cursor.drag(1, 0) })
    this.acels.set('Edit', 'Drag South', 'Alt+ArrowDown', () => { this.cursor.drag(0, -1) })
    this.acels.set('Edit', 'Drag West', 'Alt+ArrowLeft', () => { this.cursor.drag(-1, 0) })
    this.acels.set('Edit', 'Drag North(Leap)', 'CmdOrCtrl+Alt+ArrowUp', () => { this.cursor.drag(0, this.grid.h) })
    this.acels.set('Edit', 'Drag East(Leap)', 'CmdOrCtrl+Alt+ArrowRight', () => { this.cursor.drag(this.grid.w, 0) })
    this.acels.set('Edit', 'Drag South(Leap)', 'CmdOrCtrl+Alt+ArrowDown', () => { this.cursor.drag(0, -this.grid.h) })
    this.acels.set('Edit', 'Drag West(Leap)', 'CmdOrCtrl+Alt+ArrowLeft', () => { this.cursor.drag(-this.grid.w, 0) })

    this.acels.set('Project', 'Find', 'CmdOrCtrl+J', () => { this.commander.start('find:') })
    this.acels.set('Project', 'Inject', 'CmdOrCtrl+B', () => { this.commander.start('inject:') })
    this.acels.set('Project', 'Toggle Commander', 'CmdOrCtrl+K', () => { this.commander.start() })
    this.acels.set('Project', 'Run Commander', 'Enter', () => { this.commander.run() })

    this.acels.set('Cursor', 'Toggle Insert Mode', 'CmdOrCtrl+I', () => { this.cursor.ins = !this.cursor.ins })
    this.acels.set('Cursor', 'Toggle Block Comment', 'CmdOrCtrl+/', () => { this.cursor.comment() })
    this.acels.set('Cursor', 'Trigger Operator', 'CmdOrCtrl+P', () => { this.cursor.trigger() })
    this.acels.set('Cursor', 'Reset', 'Escape', () => { this.toggleGuide(false); this.commander.stop(); this.clear(); this.clock.isPaused = false; this.cursor.reset() })

    this.acels.set('Move', 'Move North', 'ArrowUp', () => { this.cursor.move(0, 1) })
    this.acels.set('Move', 'Move East', 'ArrowRight', () => { this.cursor.move(1, 0) })
    this.acels.set('Move', 'Move South', 'ArrowDown', () => { this.cursor.move(0, -1) })
    this.acels.set('Move', 'Move West', 'ArrowLeft', () => { this.cursor.move(-1, 0) })
    this.acels.set('Move', 'Move North(Leap)', 'CmdOrCtrl+ArrowUp', () => { this.cursor.move(0, this.grid.h) })
    this.acels.set('Move', 'Move East(Leap)', 'CmdOrCtrl+ArrowRight', () => { this.cursor.move(this.grid.w, 0) })
    this.acels.set('Move', 'Move South(Leap)', 'CmdOrCtrl+ArrowDown', () => { this.cursor.move(0, -this.grid.h) })
    this.acels.set('Move', 'Move West(Leap)', 'CmdOrCtrl+ArrowLeft', () => { this.cursor.move(-this.grid.w, 0) })
    this.acels.set('Move', 'Scale North', 'Shift+ArrowUp', () => { this.cursor.scale(0, 1) })
    this.acels.set('Move', 'Scale East', 'Shift+ArrowRight', () => { this.cursor.scale(1, 0) })
    this.acels.set('Move', 'Scale South', 'Shift+ArrowDown', () => { this.cursor.scale(0, -1) })
    this.acels.set('Move', 'Scale West', 'Shift+ArrowLeft', () => { this.cursor.scale(-1, 0) })
    this.acels.set('Move', 'Scale North(Leap)', 'CmdOrCtrl+Shift+ArrowUp', () => { this.cursor.scale(0, this.grid.h) })
    this.acels.set('Move', 'Scale East(Leap)', 'CmdOrCtrl+Shift+ArrowRight', () => { this.cursor.scale(this.grid.w, 0) })
    this.acels.set('Move', 'Scale South(Leap)', 'CmdOrCtrl+Shift+ArrowDown', () => { this.cursor.scale(0, -this.grid.h) })
    this.acels.set('Move', 'Scale West(Leap)', 'CmdOrCtrl+Shift+ArrowLeft', () => { this.cursor.scale(-this.grid.w, 0) })

    this.acels.set('Clock', 'Play/Pause', 'Space', () => { if (this.cursor.ins) { this.cursor.move(1, 0) } else { this.clock.togglePlay(false) } })
    this.acels.set('Clock', 'Frame By Frame', 'CmdOrCtrl+F', () => { this.clock.touch() })
    this.acels.set('Clock', 'Reset Frame', 'CmdOrCtrl+Shift+R', () => { this.clock.setFrame(0) })
    this.acels.set('Clock', 'Incr. Speed', '>', () => { this.clock.modSpeed(1) })
    this.acels.set('Clock', 'Decr. Speed', '<', () => { this.clock.modSpeed(-1) })
    this.acels.set('Clock', 'Incr. Speed(10x)', 'CmdOrCtrl+>', () => { this.clock.modSpeed(10, true) })
    this.acels.set('Clock', 'Decr. Speed(10x)', 'CmdOrCtrl+<', () => { this.clock.modSpeed(-10, true) })

    this.acels.set('View', 'Toggle Retina', 'Tab', () => { this.toggleRetina() })
    this.acels.set('View', 'Toggle Guide', 'CmdOrCtrl+G', () => { this.toggleGuide() })
    this.acels.set('View', 'Incr. Col', ']', () => { this.modGrid(1, 0) })
    this.acels.set('View', 'Decr. Col', '[', () => { this.modGrid(-1, 0) })
    this.acels.set('View', 'Incr. Row', '}', () => { this.modGrid(0, 1) })
    this.acels.set('View', 'Decr. Row', '{', () => { this.modGrid(0, -1) })
    this.acels.set('View', 'Zoom In', 'CmdOrCtrl+=', () => { this.modZoom(0.0625) })
    this.acels.set('View', 'Zoom Out', 'CmdOrCtrl+-', () => { this.modZoom(-0.0625) })
    this.acels.set('View', 'Zoom Reset', 'CmdOrCtrl+0', () => { this.modZoom(1, true) })

    this.acels.set('Midi', 'Play/Pause Midi', 'CmdOrCtrl+Space', () => { this.clock.togglePlay(true) })
    this.acels.set('Midi', 'Next Input Device', 'CmdOrCtrl+,', () => { this.clock.setFrame(0); this.io.midi.selectNextInput() })
    this.acels.set('Midi', 'Next Output Device', 'CmdOrCtrl+.', () => { this.clock.setFrame(0); this.io.midi.selectNextOutput() })
    this.acels.set('Midi', 'Refresh Devices', 'CmdOrCtrl+Shift+M', () => { this.io.midi.refresh() })

    this.acels.set('Communication', 'Choose OSC Port', 'alt+O', () => { this.commander.start('osc:') })
    this.acels.set('Communication', 'Choose UDP Port', 'alt+U', () => { this.commander.start('udp:') })

    this.acels.set('Song', 'Toggle Song Panel', 'CmdOrCtrl+T', () => { this.song.toggle() })
    this.acels.set('Song', 'Save Song File', 'CmdOrCtrl+Shift+E', () => { this.song.exportFile() })
    this.acels.set('Song', 'Open Song File', 'CmdOrCtrl+Shift+I', () => { this.song.importFile() })

    this.acels.install(window)
    this.acels.pipe(this.commander)
  }

  this.start = () => {
    console.info('Client', 'Starting..')
    console.info(`${this.acels}`)
    this.theme.start()
    this.io.start()
    this.history.bind(this.orca, 's')
    this.history.record(this.orca.s)
    this.clock.start()
    this.cursor.start()

    this.reset()
    this.modZoom()
    this.isStarted = true
    this.settings.start()
    this.el.className = 'ready'
    this.typed.t0 = performance.now()

    this.toggleGuide()
  }

  this.reset = () => {
    this.orca.reset()
    this.resize()
    this.source.new()
    this.history.reset()
    this.cursor.reset()
    this.clock.play()
  }

  this.run = () => {
    this.io.clear()
    this.clock.run()
    this.song.tick()
    this.orca.run()
    this.io.run()
    this.update()
  }

  this.update = () => {
    if (document.hidden === true) { return }
    this.clear()
    this.ports = this.findPorts()
    this.drawProgram()
    this.drawFrame()
    this.drawInterface()
    this.drawGuide()
    this.song.draw()
    this.drawHeader()
    if (this.redraw) { this.redraw = false; requestAnimationFrame(() => this.update()) }
  }

  // Motion: anything still moving asks for one more frame.
  this.again = () => { this.redraw = true }

  this.drawHeader = () => {
    const h = this.header
    const age = (performance.now() - this.typed.t0) / 1000
    const n = Math.min(this.typed.text.length, Math.floor(Math.max(0, age) * 26))
    const set = (sel, v) => { const el = h.querySelector(sel); if (el.textContent !== v) { el.textContent = v } }
    set('[data-t]', this.typed.text.slice(0, n))
    const done = this.typed.text.length / 26
    h.querySelector('[data-c]').style.visibility = age < done || (age < done + 2 && age % 0.5 < 0.25) ? 'visible' : 'hidden'
    if (age < done + 2.2) { this.again() }
    set('[data-s]', age > done ? 'livecoding grid' : '')
    const p = h.querySelector('[data-p]')
    set('[data-p]', `${this.clock.speed.value} bpm`)
    const on = this.clock.isPaused ? 'pill' : 'pill on'
    if (p.className !== on) { p.className = on }
  }

  // A value that flaps when it changes: characters settle left to right, like a departure board.
  this.flap = (key, text) => {
    const now = performance.now()
    let st = this.flaps[key]
    // a value that keeps changing settles instead of flapping again and again
    if (!st || st.text !== text) { st = this.flaps[key] = { text, t: st && now - st.t > 1000 ? now : st ? st.t : 0 } }
    const age = (now - st.t) / 1000
    if (age > 0.08 + 0.03 * text.length) { return text }
    this.again()
    const pool = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#%*+'
    return text.split('').map((c, i) => c === ' ' || age > 0.08 + 0.03 * i ? c : pool[Math.floor(Math.random() * pool.length)]).join('')
  }

  // The measuring frame: dotted, eight square handles, an orange tag naming what is under the cursor.
  this.drawFrame = () => {
    const r = this.cursor.toRect()
    const now = performance.now()
    if (!this.glide) { this.glide = { ...r, t: now } }
    const g = this.glide
    const k = 1 - Math.exp(-(now - g.t) / 55)
    g.t = now
    for (const key of ['x', 'y', 'w', 'h']) {
      g[key] += (r[key] - g[key]) * k
      if (Math.abs(r[key] - g[key]) < 0.01) { g[key] = r[key] } else { this.again() }
    }
    const c = this.context
    const s = this.scale
    const ws = this.tile.ws
    const hs = this.tile.hs
    const pad = Math.round(2 * s)
    const x0 = Math.round(g.x * ws) - pad + 0.5
    const y0 = Math.round(g.y * hs) - pad + 0.5
    const x1 = Math.round((g.x + g.w) * ws) + pad - 0.5
    const y1 = Math.round((g.y + g.h) * hs) + pad - 0.5
    const orange = this.theme.active.b_med
    c.save()
    c.strokeStyle = orange
    c.lineWidth = Math.max(1, Math.round(s))
    c.setLineDash([Math.max(1, Math.round(s)), Math.max(2, Math.round(2 * s))])
    c.strokeRect(x0, y0, x1 - x0, y1 - y0)
    c.setLineDash([])
    const hz = Math.max(3, Math.round(3.5 * s))
    for (const fx of [0, 0.5, 1]) {
      for (const fy of [0, 0.5, 1]) {
        if (fx === 0.5 && fy === 0.5) { continue }
        if ((fx === 0.5 && g.w < 3) || (fy === 0.5 && g.h < 3)) { continue }
        const hx = Math.round(x0 + (x1 - x0) * fx - hz / 2)
        const hy = Math.round(y0 + (y1 - y0) * fy - hz / 2)
        c.fillStyle = this.theme.active.background
        c.fillRect(hx, hy, hz, hz)
        c.strokeRect(hx + 0.5, hy + 0.5, hz - 1, hz - 1)
      }
    }
    const what = this.cursor.inspect()
    const label = what === 'multi' ? `${r.w}x${r.h}` : what === 'empty' ? '' : what.toLowerCase()
    if (label) {
      c.font = `${Math.round(hs * 0.56)}px plex_mono, monospace`
      c.textAlign = 'left'
      c.textBaseline = 'middle'
      const tw = c.measureText(label).width + Math.round(8 * s)
      const th = Math.round(hs * 0.82)
      let tx = x1 + Math.round(5 * s)
      if (tx + tw > this.el.width) { tx = x0 - Math.round(5 * s) - tw }
      const ty = Math.round((y0 + y1) / 2 - th / 2)
      c.fillStyle = orange
      c.fillRect(tx, ty, tw, th)
      c.fillStyle = this.theme.active.f_inv
      c.fillText(label, tx + Math.round(4 * s), ty + th / 2 + 0.5)
    }
    c.restore()
    this.applyFont()
  }

  this.whenOpen = (file, text) => {
    const lines = text.trim().split(/\r?\n/)
    const w = lines[0].length
    const h = lines.length
    const s = lines.join('\n').trim()

    this.orca.load(w, h, s)
    this.history.reset()
    this.history.record(this.orca.s)
    this.resize()
  }

  this.setGrid = (w, h) => {
    this.grid.w = w
    this.grid.h = h
    this.update()
  }

  this.toggleRetina = () => {
    this.scale = this.scale === 1 ? window.devicePixelRatio : 1
    console.log('Client', `Pixel resolution: ${this.scale}`)
    this.resize(true)
  }

  this.toggleGuide = (force = null) => {
    const display = force !== null ? force : this.guide !== true
    if (display === this.guide) { return }
    console.log('Client', `Toggle Guide: ${display}`)
    this.guide = display
    this.update()
  }

  this.modGrid = (x = 0, y = 0) => {
    const w = clamp(this.grid.w + x, 4, 16)
    const h = clamp(this.grid.h + y, 4, 16)
    this.setGrid(w, h)
  }

  this.modZoom = (mod = 0, reset = false) => {
    this.tile = {
      w: reset ? 10 : this.tile.w * (mod + 1),
      h: reset ? 15 : this.tile.h * (mod + 1),
      ws: Math.floor(this.tile.w * this.scale),
      hs: Math.floor(this.tile.h * this.scale)
    }
    localStorage.setItem('tilew', this.tile.w)
    localStorage.setItem('tileh', this.tile.h)
    this.resize(true)
  }

  //

  this.isCursor = (x, y) => {
    return x === this.cursor.x && y === this.cursor.y
  }

  this.isMarker = (x, y) => {
    return x % this.grid.w === 0 && y % this.grid.h === 0
  }

  this.isNear = (x, y) => {
    return x > (parseInt(this.cursor.x / this.grid.w) * this.grid.w) - 1 && x <= ((1 + parseInt(this.cursor.x / this.grid.w)) * this.grid.w) && y > (parseInt(this.cursor.y / this.grid.h) * this.grid.h) - 1 && y <= ((1 + parseInt(this.cursor.y / this.grid.h)) * this.grid.h)
  }

  this.isLocals = (x, y) => {
    return this.isNear(x, y) === true && (x % (this.grid.w / 4) === 0 && y % (this.grid.h / 4) === 0) === true
  }

  this.isInvisible = (x, y) => {
    return this.orca.glyphAt(x, y) === '.' && !this.isMarker(x, y) && !this.cursor.selected(x, y) && !this.isLocals(x, y) && !this.ports[this.orca.indexAt(x, y)] && !this.orca.lockAt(x, y)
  }

  this.findPorts = () => {
    const a = new Array((this.orca.w * this.orca.h) - 1)
    for (const operator of this.orca.runtime) {
      if (this.orca.lockAt(operator.x, operator.y)) { continue }
      const ports = operator.getPorts()
      for (const port of ports) {
        const index = this.orca.indexAt(port[0], port[1])
        a[index] = port
      }
    }
    return a
  }

  // Interface

  this.makeTheme = (type) => {
    // Operator
    if (type === 0) { return { bg: this.theme.active.b_med, fg: this.theme.active.f_inv } }
    // Haste
    if (type === 1) { return { fg: this.theme.active.b_med } }
    // Input
    if (type === 2) { return { fg: this.theme.active.b_high } }
    // Output
    if (type === 3) { return { bg: this.theme.active.b_high, fg: this.theme.active.f_inv } }
    // Selected
    if (type === 4) { return { bg: this.theme.active.b_inv, fg: this.theme.active.f_inv } }
    // Locked
    if (type === 5) { return { fg: this.theme.active.f_med } }
    // Reader
    if (type === 6) { return { fg: this.theme.active.b_inv } }
    // Invisible
    if (type === 7) { return {} }
    // Output Bang
    if (type === 8) { return { bg: this.theme.active.b_low, fg: this.theme.active.f_high } }
    // Output Reader
    if (type === 9) { return { bg: this.theme.active.b_inv, fg: this.theme.active.background } }
    // Reader+Background
    if (type === 10) { return { bg: this.settings.background(), fg: this.theme.active.f_high } }
    // Clock(yellow fg)
    if (type === 11) { return { fg: this.theme.active.b_inv } }
    // Selected cells on the grid: a dark field inside the measuring frame
    if (type === 12) { return { bg: this.theme.active.b_low, fg: this.theme.active.f_high } }
    // Default
    return { fg: this.theme.active.f_low }
  }

  // Canvas

  // Row the footer is drawn on: the grid's last row + 1, or higher when the grid
  // is taller than the window (same sizing as resize(): two rows kept for the footer).
  this.footerRow = () => {
    const fit = Math.ceil((window.innerHeight - 60) / this.tile.h) - 2
    return Math.max(1, Math.min(this.orca.h, fit))
  }

  this.applyFont = () => {
    if (!this.tile.hs) { return }
    this.context.font = `${this.tile.hs * 0.75}px ${this.settings.fontStack()}`
  }

  this.clear = () => {
    this.context.clearRect(0, 0, this.el.width, this.el.height)
  }

  this.drawProgram = () => {
    const selection = this.cursor.read()
    for (let y = 0; y < this.orca.h; y++) {
      for (let x = 0; x < this.orca.w; x++) {
        // Handle blanks
        if (this.isInvisible(x, y)) { continue }
        // Make Glyph
        const g = this.orca.glyphAt(x, y)
        // Get glyph
        const glyph = g !== '.' ? g : this.isCursor(x, y) ? (this.clock.isPaused ? '~' : '@') : this.isMarker(x, y) ? '+' : g
        // Make Style
        this.drawSprite(x, y, glyph, this.makeStyle(x, y, glyph, selection))
      }
    }
  }

  this.makeStyle = (x, y, glyph, selection) => {
    if (this.cursor.selected(x, y)) { return 12 }
    const isLocked = this.orca.lockAt(x, y)
    if (selection === glyph && isLocked === false && selection !== '.') { return 6 }
    if (glyph === '*' && isLocked === false) { return 2 }
    const port = this.ports[this.orca.indexAt(x, y)]
    if (port) { return port[2] }
    if (isLocked === true) { return 5 }
    return 20
  }

  this.drawInterface = () => {
    // The footer sits on the last two rows that fit in the window, so it stays
    // visible when a patch or song slot is taller than the window.
    const fy = this.footerRow()
    // Clear the footer rows and anything of the grid below them
    this.context.clearRect(0, fy * this.tile.hs, this.el.width, this.el.height - fy * this.tile.hs)
    // the footer strip: a hair line and a slightly lifted field, like Luftlinie's
    const top = fy * this.tile.hs
    this.context.fillStyle = 'rgba(233, 229, 220, 0.035)'
    this.context.fillRect(0, top, this.el.width, this.el.height - top)
    this.context.fillStyle = this.theme.active.b_low
    this.context.fillRect(0, top, this.el.width, Math.max(1, Math.round(this.scale)))
    this.write(this.flap('inspect', `${this.cursor.inspect()}`), this.grid.w * 0, fy, this.grid.w - 1)
    this.write(`${this.cursor.x},${this.cursor.y}${this.cursor.ins ? '+' : ''}`, this.grid.w * 1, fy, this.grid.w, this.cursor.ins ? 1 : 2)
    this.write(`${this.cursor.w}:${this.cursor.h}`, this.grid.w * 2, fy, this.grid.w)
    this.write(`${this.orca.f}f${this.clock.isPaused ? '~' : ''}`, this.grid.w * 3, fy, this.grid.w)
    this.write(`${this.io.inspect(this.grid.w)}`, this.grid.w * 4, fy, this.grid.w - 1)
    this.write(this.orca.f < 250 ? `< ${this.io.midi.toInputString()}` : '', this.grid.w * 5, fy, this.grid.w * 4)

    if (this.commander.isActive === true) {
      // typed, with an orange block for a cursor
      const q = `${this.commander.query}`.slice(0, this.grid.w * 4 - 1)
      this.write(q, this.grid.w * 0, fy + 1, this.grid.w * 4)
      if (performance.now() % 1000 < 600) { this.drawSprite(q.length, fy + 1, ' ', 4) }
    } else {
      this.write(this.orca.f < 25 ? `ver${this.version}` : `${Object.keys(this.source.cache).length} mods`, this.grid.w * 0, fy + 1, this.grid.w)
      this.write(this.flap('size', `${this.orca.w}x${this.orca.h}`), this.grid.w * 1, fy + 1, this.grid.w)
      this.write(`${this.grid.w}/${this.grid.h}${this.tile.w !== 10 ? ' ' + (this.tile.w / 10).toFixed(1) : ''}`, this.grid.w * 2, fy + 1, this.grid.w)
      const ck = `${this.clock}`
      const beat = ck.endsWith('*') ? '*' : '' // the beat mark blinks; only the tempo itself flaps
      this.write(this.flap('clock', beat ? ck.slice(0, -1) : ck) + beat, this.grid.w * 3, fy + 1, this.grid.w, this.clock.isPuppet ? 3 : this.io.midi.isClock ? 11 : this.clock.isPaused ? 20 : 2)
      this.write(`${display(Object.keys(this.orca.variables).join(''), this.orca.f, this.grid.w - 1)}`, this.grid.w * 4, fy + 1, this.grid.w - 1)
      this.write(this.orca.f < 250 ? `> ${this.io.midi.toOutputString()}` : '', this.grid.w * 5, fy + 1, this.grid.w * 4)
    }
  }

  this.drawGuide = () => {
    if (this.guide !== true) { return }
    const operators = Object.keys(this.library).filter((val) => { return isNaN(val) })
    // Fit the list in the visible window: as many rows as fit above the footer,
    // then columns up to 32 cells wide, narrower when the window is narrow.
    const visible = Math.min(this.orca.w, Math.floor((window.innerWidth - 60) / this.tile.w))
    const rows = Math.max(1, this.footerRow() - 3)
    const cols = Math.ceil(operators.length / rows)
    const colW = Math.max(4, Math.min(32, Math.floor((visible - 2) / cols)))
    for (const id in operators) {
      const key = operators[id]
      const oper = new this.library[key]()
      const x = (Math.floor(parseInt(id) / rows) * colW) + 2
      const y = (parseInt(id) % rows) + 2
      this.write(key, x, y, 99, 3)
      // Keep the text inside its column so columns never overlap
      this.write(oper.info, x + 2, y, colW - 3, 10)
    }
  }


  this.drawSprite = (x, y, g, type) => {
    const theme = this.makeTheme(type)
    if (theme.bg) {
      // Background-colored cells may be see-through, so wipe what is underneath first.
      if (type === 10) { this.context.clearRect(x * this.tile.ws, (y) * this.tile.hs, this.tile.ws, this.tile.hs) }
      this.context.fillStyle = theme.bg
      this.context.fillRect(x * this.tile.ws, (y) * this.tile.hs, this.tile.ws, this.tile.hs)
    }
    if (theme.fg) {
      this.context.fillStyle = theme.fg
      this.context.fillText(g, (x + 0.5) * this.tile.ws, (y + 1) * this.tile.hs)
    }
  }

  this.write = (text, offsetX, offsetY, limit = 50, type = 2) => {
    for (let x = 0; x < text.length && x < limit; x++) {
      this.drawSprite(offsetX + x, offsetY, text.substr(x, 1), type)
    }
  }

  // Resize tools

  this.resize = () => {
    const pad = 30
    const size = { w: window.innerWidth - (pad * 2), h: window.innerHeight - ((pad * 2) + this.tile.h * 2) }
    const tiles = { w: Math.ceil(size.w / this.tile.w), h: Math.ceil(size.h / this.tile.h) }
    const bounds = this.orca.bounds()

    // Clamp at limits of orca file
    if (tiles.w < bounds.w + 1) { tiles.w = bounds.w + 1 }
    if (tiles.h < bounds.h + 1) { tiles.h = bounds.h + 1 }

    this.crop(tiles.w, tiles.h)

    // Keep cursor in bounds
    if (this.cursor.x >= tiles.w) { this.cursor.moveTo(tiles.w - 1, this.cursor.y) }
    if (this.cursor.y >= tiles.h) { this.cursor.moveTo(this.cursor.x, tiles.h - 1) }

    const w = this.tile.ws * this.orca.w
    const h = (this.tile.hs + (this.tile.hs / 5)) * this.orca.h

    if (w === this.el.width && h === this.el.height) { return }

    console.log(`Resized to: ${this.orca.w}x${this.orca.h}`)

    this.el.width = w
    this.el.height = h
    this.el.style.width = `${Math.ceil(this.tile.w * this.orca.w)}px`
    this.el.style.height = `${Math.ceil((this.tile.h + (this.tile.h / 5)) * this.orca.h)}px`

    this.context.textBaseline = 'bottom'
    this.context.textAlign = 'center'
    this.applyFont()
    this.update()
  }

  this.crop = (w, h) => {
    let block = `${this.orca}`

    if (h > this.orca.h) {
      block = `${block}${`\n${'.'.repeat(this.orca.w)}`.repeat((h - this.orca.h))}`
    } else if (h < this.orca.h) {
      block = `${block}`.split(/\r?\n/).slice(0, (h - this.orca.h)).join('\n').trim()
    }

    if (w > this.orca.w) {
      block = `${block}`.split(/\r?\n/).map((val) => { return val + ('.').repeat((w - this.orca.w)) }).join('\n').trim()
    } else if (w < this.orca.w) {
      block = `${block}`.split(/\r?\n/).map((val) => { return val.substr(0, val.length + (w - this.orca.w)) }).join('\n').trim()
    }

    this.history.reset()
    this.orca.load(w, h, block, this.orca.f)
  }

  // Docs

  this.docs = () => {
    let html = ''
    const operators = Object.keys(library).filter((val) => { return isNaN(val) })
    for (const id in operators) {
      const oper = new this.library[operators[id]]()
      const ports = oper.ports.input ? Object.keys(oper.ports.input).reduce((acc, key, val) => { return acc + ' ' + key }, '') : ''
      html += `- \`${oper.glyph.toUpperCase()}\` **${oper.name}**${ports !== '' ? '(' + ports.trim() + ')' : ''}: ${oper.info}.\n`
    }
    return html
  }

  // Events

  window.addEventListener('dragover', (e) => {
    e.stopPropagation()
    e.preventDefault()
    e.dataTransfer.dropEffect = 'copy'
  })

  window.addEventListener('drop', (e) => {
    e.preventDefault()
    e.stopPropagation()
    for (const file of e.dataTransfer.files) {
      if (/\.(song|orca-song|orcasong|json)$/i.test(file.name)) {
        if (this.song) {
          this.source.read(file, (f, text) => this.song.use(text, file.path))
        }
        return
      }
      if (file.name.indexOf('.orca') < 0) { continue }
      this.toggleGuide(false)
      this.source.read(file, null, true)
      this.commander.start('inject:' + file.name.replace('.orca', ''))
    }
  })

  window.onresize = (e) => {
    this.resize()
  }

  // Helpers

  function display (str, f, max) { return str.length < max ? str : str.slice(f % str.length) + str.substr(0, f % str.length) }
  function clamp (v, min, max) { return v < min ? min : v > max ? max : v }
}
