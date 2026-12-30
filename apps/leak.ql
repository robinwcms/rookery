// A program with a fault, so you can watch the warden catch it.
// It keeps everything it makes and never lets go.
window("Leak", 260, 130)
let kept = []
while true {
  for i in 0..60 { push(kept, "this string is never released, number " + i + " of batch " + len(kept)) }
  let more = []
  for i in 0..350 { push(more, i) }
  push(kept, more)
  clear(0xfffefa)
  text(16, 16, "Holding on to", 0x6d675a, 1)
  text(16, 40, len(kept) + " things", 0x17130a, 3)
  text(16, 84, "and never letting go", 0x6d675a, 1)
  show()
  while event() != nil { }
  wait(60)
}
