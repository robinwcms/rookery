// Clock.
let R = 120
window("Clock", 280, 280)
fn hand(turns, length, width, color) {
  let a = turns * 6.28318
  line(140 - sin(a) * 16, 140 + cos(a) * 16, 140 + sin(a) * length, 140 - cos(a) * length, width, color)
}
while true {
  let t = clock()
  clear(0xf2c12e)
  circle(140, 140, R + 6, 0x17130a)
  circle(140, 140, R, 0xfffefa)
  for i in 0..60 {
    let a = i * 0.104720
    let n = 8
    let w = 1
    if i % 5 == 0 { n = 18 w = 4 }
    line(140 + sin(a) * (R - 6), 140 - cos(a) * (R - 6), 140 + sin(a) * (R - n), 140 - cos(a) * (R - n), w, 0x17130a)
  }
  hand((t[0] % 12 + t[1] / 60) / 12, 62, 8, 0x17130a)
  hand((t[1] + t[2] / 60) / 60, 92, 5, 0x17130a)
  hand(t[2] / 60, 98, 2, 0xd2341a)
  circle(140, 140, 6, 0xd2341a)
  show()
  while event() != nil { }
  wait(200)
}
