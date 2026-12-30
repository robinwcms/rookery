// Snake. Arrow keys, or click where you want to go.
let S = 20
let W = 22
let H = 17
window("Snake", W * S, H * S + 34)
let ink = 0x17130a
let snake = []
let dir = [1, 0]
let food = [0, 0]
let score = 0
let best = num(read("snake-best.txt") or "0") or 0
let dead = false
let waiting = true

fn drop() {
  let ok = false
  while not ok {
    food = [rand(W), rand(H)]
    ok = true
    for p in snake { if p[0] == food[0] and p[1] == food[1] { ok = false } }
  }
}
fn restart() {
  snake = [[8, 8], [7, 8], [6, 8], [5, 8]]
  dir = [1, 0]
  score = 0
  dead = false
  drop()
}
fn turn(x, y) { waiting = false if snake[1][0] != snake[0][0] + x or snake[1][1] != snake[0][1] + y { dir = [x, y] } }
fn step() {
  let h = [snake[0][0] + dir[0], snake[0][1] + dir[1]]
  if h[0] < 0 or h[1] < 0 or h[0] >= W or h[1] >= H { dead = true }
  for i in 0..len(snake) - 1 { if snake[i][0] == h[0] and snake[i][1] == h[1] { dead = true } }
  if dead {
    if score > best { best = score write("snake-best.txt", str(best)) }
    return
  }
  insert(snake, 0, h)
  if h[0] == food[0] and h[1] == food[1] { score += 1 drop() } else { pop(snake) }
}
fn draw() {
  clear(0xf7e9b8)
  rect(0, H * S, W * S, 34, ink)
  text(12, H * S + 7, "Score " + score, 0xf2c12e, 2)
  let b = "Best " + best
  text(W * S - textwidth(b, 2) - 12, H * S + 7, b, 0xf7e9b8, 2)
  circle(food[0] * S + 10, food[1] * S + 10, 8, 0xd2341a)
  for i in 0..len(snake) {
    let p = snake[i]
    if i == 0 { box(p[0] * S, p[1] * S, S, S, 7, ink) circle(p[0] * S + 10 + dir[0] * 4, p[1] * S + 10 + dir[1] * 4, 3, 0xf2c12e) }
    else { box(p[0] * S + 1, p[1] * S + 1, S - 2, S - 2, 5, 0x3a3320) }
  }
  if waiting { let t = "Press an arrow key or click to start" text(W * S / 2 - textwidth(t, 1) / 2, H * S / 2 + 34, t, ink, 1) }
  if dead {
    box(W * S / 2 - 110, H * S / 2 - 36, 220, 72, 10, ink)
    text(W * S / 2 - textwidth("Ouch", 3) / 2, H * S / 2 - 30, "Ouch", 0xf2c12e, 3)
    text(W * S / 2 - textwidth("Press space or click", 1) / 2, H * S / 2 + 4, "Press space or click", 0xf7e9b8, 1)
  }
  show()
}
restart()
let last = time()
while true {
  let e = event()
  while e != nil {
    if e.kind == "key" {
      if e.key == "up" { turn(0, -1) }
      if e.key == "down" { turn(0, 1) }
      if e.key == "left" { turn(-1, 0) }
      if e.key == "right" { turn(1, 0) }
      if e.key == "space" and dead { restart() }
    }
    if e.kind == "down" {
      if dead { restart() } else {
        let dx = e.x - snake[0][0] * S
        let dy = e.y - snake[0][1] * S
        if abs(dx) > abs(dy) { if dx > 0 { turn(1, 0) } else { turn(-1, 0) } } else { if dy > 0 { turn(0, 1) } else { turn(0, -1) } }
      }
    }
    e = event()
  }
  if not dead and not waiting and time() - last > max(60, 140 - score * 3) { last = time() step() }
  draw()
  wait(25)
}
