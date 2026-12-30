// Breakout. Move with the mouse, a finger, or the left and right keys.
let W = 440
let H = 360
window("Breakout", W, H)
let shades = [0xd2341a, 0xe07b39, 0xf2c12e, 0x2e7d5b, 0x2f56b0]
let bricks = []
let ball = {x: 0, y: 0, vx: 0, vy: 0, held: true}
let px = W / 2
let lives = 3
let level = 1
let score = 0

fn build() {
  bricks = []
  for row in 0..5 { for col in 0..8 { push(bricks, {x: 12 + col * 52, y: 44 + row * 22, color: shades[row], worth: 5 - row}) } }
}
fn serve() { ball = {x: px, y: H - 40, vx: 0, vy: 0, held: true} }
fn launch() {
  if lives <= 0 { lives = 3 level = 1 score = 0 build() serve() return }
  if ball.held {
    ball.held = false
    ball.vx = (rand(100) - 50) / 20
    ball.vy = -4 - level * 0.4
  }
}
fn move() {
  if ball.held { ball.x = px return }
  ball.x += ball.vx
  ball.y += ball.vy
  if ball.x < 7 { ball.x = 7 ball.vx = abs(ball.vx) }
  if ball.x > W - 7 { ball.x = W - 7 ball.vx = -abs(ball.vx) }
  if ball.y < 37 { ball.y = 37 ball.vy = abs(ball.vy) }
  if ball.vy > 0 and ball.y > H - 32 and ball.y < H - 14 and abs(ball.x - px) < 44 {
    ball.vy = -abs(ball.vy)
    ball.vx = (ball.x - px) / 8
  }
  if ball.y > H + 10 { lives -= 1 serve() }
  for i in 0..len(bricks) {
    let b = bricks[i]
    if ball.x > b.x - 6 and ball.x < b.x + 54 and ball.y > b.y - 6 and ball.y < b.y + 24 {
      score += b.worth
      if ball.x < b.x or ball.x > b.x + 48 { ball.vx = -ball.vx } else { ball.vy = -ball.vy }
      remove(bricks, i)
      break
    }
  }
  if len(bricks) == 0 { level += 1 build() serve() }
}
fn draw() {
  clear(0x17130a)
  text(12, 6, "Score " + score, 0xfffefa, 2)
  let right = "Lives " + lives + "   Level " + level
  text(W - 12 - textwidth(right, 2), 6, right, 0xfffefa, 2)
  for b in bricks { box(b.x, b.y, 48, 18, 4, b.color) }
  box(px - 38, H - 26, 76, 10, 5, 0xf2c12e)
  circle(ball.x, ball.y, 6, 0xfffefa)
  let note = ""
  if ball.held { note = "Click or press space" }
  if lives <= 0 { note = "Game over. Click to play again" }
  text(W / 2 - textwidth(note, 1) / 2, H / 2 + 20, note, 0xfffefa, 1)
  show()
}
build()
serve()
while true {
  let e = event()
  while e != nil {
    if e.kind == "move" or e.kind == "down" { px = e.x }
    if e.kind == "down" or (e.kind == "key" and e.key == "space") { launch() }
    e = event()
  }
  if held("left") { px -= 7 }
  if held("right") { px += 7 }
  px = max(38, min(W - 38, px))
  if lives > 0 { move() }
  draw()
  wait(16)
}
