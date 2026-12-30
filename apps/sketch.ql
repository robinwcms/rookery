// Sketch. Draw with the mouse or a finger.
let W = 480
let H = 340
window("Sketch", W, H)
let colors = [0x17130a, 0xd2341a, 0xf2c12e, 0x2e7d5b, 0x2f56b0, 0xb0508f, 0xffffff]
let pick = 0
let size = 5
let paper = 0xfffefa
let lastx = -1
let lasty = -1

fn bar() {
  rect(0, H - 48, W, 48, 0xece7d8)
  for i in 0..len(colors) {
    if i == pick { circle(28 + i * 40, H - 24, 17, 0x17130a) circle(28 + i * 40, H - 24, 15, 0xece7d8) }
    circle(28 + i * 40, H - 24, 12, colors[i])
  }
  for i in 0..3 {
    let r = 3 + i * 4
    if size == r + 2 { circle(326 + i * 34, H - 24, 16, 0xffffff) }
    circle(326 + i * 34, H - 24, r, 0x17130a)
  }
  text(W - 52, H - 34, "Clear", 0x17130a, 2)
}
clear(paper)
bar()
show()
while true {
  let changed = false
  let e = event()
  while e != nil {
    if e.kind == "down" and e.y > H - 48 {
      if e.x < 290 { pick = min(6, floor((e.x - 8) / 40)) }
      else if e.x < 412 { size = 5 + 4 * max(0, min(2, floor((e.x - 309) / 34))) }
      else { clear(paper) }
      bar()
      changed = true
    } else if (e.kind == "down" or e.kind == "move") and mousedown() and e.y < H - 48 {
      if lastx >= 0 and e.kind == "move" { line(lastx, lasty, e.x, e.y, size * 2 - 1, colors[pick]) }
      circle(e.x, e.y, size, colors[pick])
      lastx = e.x
      lasty = e.y
      bar()
      changed = true
    }
    if e.kind == "up" { lastx = -1 }
    if e.kind == "down" and e.y < H - 48 { lastx = e.x lasty = e.y }
    e = event()
  }
  if changed { show() }
  wait(12)
}
