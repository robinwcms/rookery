// Another faulty program: it counts forever and never waits.
window("Hog", 240, 90)
clear(0xfffefa)
text(16, 16, "Counting, very busily.", 0x17130a, 2)
text(16, 44, "The warden will notice.", 0x6d675a, 1)
show()
let n = 0
while true { n += 1 }
