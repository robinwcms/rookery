"""End-to-end tests against the real kernel in QEMU. Suites are independent VMs and run in parallel."""
import sys,os,time,re,subprocess,tempfile,traceback
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0,"tools"); from vm import VM
OUT="build/shots"; os.makedirs(OUT,exist_ok=True)
def ok(c,m): assert c,m
CARD=lambda v,yes=True:None
def answer(v,yes=True,narrow=False):
    """Answer the open card by finding its red button on screen."""
    from PIL import Image
    time.sleep(.25); f=v.d+"/c.png"; v.shot(f); im=Image.open(f).convert("RGB"); w,h=im.size
    for y in range(h-60,110,-1):
        x=0
        while x<(w if narrow else 480):
            if im.getpixel((x,y))!=(0xd2,0x34,0x1a): x+=1; continue
            e=x
            while e<w and im.getpixel((e,y))==(0xd2,0x34,0x1a): e+=1
            if 50<e-x<200: v.click(x+15 if yes else e+30,y-8); return
            x=e+1
    raise AssertionError("no card on screen")

LANG=r'''
let bad = 0
fn eq(got, want, what) { if str(got) != str(want) { bad += 1 print("FAIL " + what + ": got " + got + " want " + want) } }
eq(2 + 3 * 4, 14, "precedence")  eq((2 + 3) * 4, 20, "brackets")  eq(-2 + 5, 3, "negation")  eq(7 % 3, 1, "mod")  eq(-1 % 5, 4, "negative mod")
eq(1 / 4, 0.25, "division")  eq(10 - 3 - 2, 5, "left to right")  eq("a" + 1 + true, "a1true", "joining")
eq(1 < 2 and 2 < 3, true, "and")  eq(nil or 5, 5, "or value")  eq(not nil, true, "not")  eq("abc" < "abd", true, "string compare")
let a = [1, 2, 3]  a[1] += 5  eq(a, [1, 7, 3], "index assign")  a[3] = 9  eq(len(a), 4, "append by index")
let m = {x: 1, name: "bo", in: 4}  m.x += 2  m["y"] = a  m.y[0] = 8  eq(m.x, 3, "field")  eq(a[0], 8, "shared")  eq(m.in, 4, "keyword key")  eq(m.zip, nil, "missing key")
let t = 0  for i in 0..10 { if i == 3 { continue } if i == 7 { break } let z = i  t += z }  eq(t, 18, "for break continue")
t = 0  for i in 10..0 step -2 { t += i }  eq(t, 30, "step down")   t = 0  for v in [4, 5, 6] { for w in "ab" { let q = v  t += q } }  eq(t, 30, "nested for in")
let ks = ""  for k in {p: 1, q: 2} { ks += k }  eq(ks, "pq", "map keys")
t = 0  while true { t += 1  let u = t  if u > 4 { break } }  eq(t, 5, "while break with local")
fn fib(n) { if n < 2 { return n } return fib(n - 1) + fib(n - 2) }  eq(fib(15), 610, "recursion")
fn later() { return early() }  fn early() { return "yes" }  eq(later(), "yes", "forward reference")
fn none() { let q = 3 }  eq(none(), nil, "no return")   fn apply(f, x) { return f(x) }  eq(apply(fib, 7), 13, "function value")
fn step(step) { return step * 2 }  eq(step(4), 8, "step is not reserved")
fn early2(n) { for i in 0..100 { for j in [1, 2] { if i == n { return i * j } } } }  eq(early2(6), 6, "return inside loops")
let y = 5
-y
eq(y, 5, "newline minus")
eq(split("a,b,,c", ","), ["a", "b", "", "c"], "split")  eq(join([1, 2, 3], "-"), "1-2-3", "join")  eq(slice("hello", 1, 3), "el", "slice")  eq(slice([1, 2, 3], -2), [2, 3], "slice end")
eq(find("hello", "ll"), 2, "find")  eq(num("12.5"), 12.5, "num")  eq(num("x"), nil, "num bad")  eq(floor(-1.5), -2, "floor")  eq(round(2.5), 3, "round")  eq(max(1, 9, 3), 9, "max")  eq(min([4, 2]), 2, "min array")
eq(round(sin(1.5707963) * 1000), 1000, "sin")  eq(round(cos(0) * 1000), 1000, "cos")  eq(sqrt(81), 9, "sqrt")  eq(pow(2, 10), 1024, "pow")  eq(round(pow(2, 0.5) * 1000), 1414, "root")  eq(round(atan2(1, 1) * 1000), 785, "atan2")
eq(0xff, 255, "hex")  eq(rgb(1, 2, 3), 66051, "rgb")  eq(upper("ab") + lower("CD"), "ABcd", "case")  eq(chr(65) + ord("a"), "A97", "chr ord")  eq(sort([3, 1, 2]), [1, 2, 3], "sort")  eq(1000000 * 1000000, 1000000000000, "large")  eq(0.1 + 0.2, 0.3, "decimals print clean")
insert(a, 0, 5)  eq(a[0], 5, "insert")  eq(remove(a, 0), 5, "remove")  eq(pop(a), 9, "pop")
write("t.txt", "hi there")  eq(read("t.txt"), "hi there", "files")  eq(read("nope.txt"), nil, "missing file")
let keep = []  for i in 0..60000 { let s = "item " + i + " padding padding"  if i % 1000 == 0 { push(keep, s) } }  eq(keep[59], "item 59000 padding padding", "garbage collection")
print("LANG " + bad + " failures")
'''
ERR={"e1":("let x = 1\nprint(y)","line 2: y is not defined"),"e2":("let a = [1]\n\nprint(a[4])","line 3: position 4 is outside this list of 1"),"e3":("fn f(a) { return a }\nf()","line 2: f needs 1 values but was given 0"),"e4":("if true {\nprint(1)","never closed"),
 "e5":("fn f() { return f() + 1 }\nf()","itself forever"),"e6":("rect(1, 2)","rect needs 5 values but was given 2"),"e7":('let s = "abc\n',"no closing quote"),"e8":("let x = nil\nx.y = 2","line 2: can't set a field on nil"),"e9":("let a=1\nlet b = a / 0","division by zero")}
def prog(n,s): return f'<act tool="write_program"><name>{n}</name><text>{s}</text></act>'
def turns(b):
    o=[];b=b.encode();i=0
    while i<len(b):
        j=b.index(b"\n",i); r,n=b[i:j].split(); n=int(n); o.append((r.decode(),b[j+1:j+1+n].decode())); i=j+2+n
    return o

def t_language():
    def brain(w,b):
        t=turns(b); u=t[-1][1]
        if u.startswith("<result"): return "Result: "+u
        k=u.split()[-1]; return prog(k,LANG if k=="lang" else ERR[k][0])
    v=VM(brain=brain)
    try:
        v.send("@L 1 Claude\n"); v.wait("is connected")
        v.say("please examine the thing called lang",r"LANG \d+ failures",20); time.sleep(.2); t=v.text(); ok("LANG 0 failures" in t,"\n".join(l for l in t.split("\n") if "FAIL" in l))
        for k,(_,want) in ERR.items():
            m=v.mark(); v.say(f"please examine the thing called {k}",r"chat\|1\|rook\|Claude\|Result.*",12); v.wait("Result:",5,m); time.sleep(.1); seg=v.text()[m:]; ok(want in seg,f"{k}: wanted {want!r} in {seg[-500:]}")
        return f"{LANG.count('eq(')-1} language checks, {len(ERR)} error messages"
    finally: v.close()

def t_offline():
    v=VM()
    try:
        S=[("open snake",r"Opened snake"),("make a note called ideas saying build a kite",r"Saved ideas.txt, 12"),("add fly it on sunday to ideas",r"Added to ideas"),("what does ideas say",r"build a kite\nfly it on sunday"),
         ("where did i mention kite",r"ideas.txt: build a kite"),("rename ideas to plans",r"Renamed ideas.txt to plans.txt"),("undo",r"back to ideas.txt"),("what is 18% of 240",r"43\.2"),("48 * (12 + 3) / 7",r"102\.857143"),("what is 5 / 0","divides by zero"),
         ("what's running?",r"snake: \d+% cpu"),("give snake more cpu","more processor"),("close snake","Closed snake"),("what's running?","No programs"),("switch to night","set to night"),("make it noon","set to noon"),
         ("remind me in 2 seconds to stretch",r"tell you in 2 seconds to stretch"),("open zebra",r"no program or file called zebra"),("why is the sky blue","needs the larger model"),("make me a pong game","needs the larger model"),("undo",r"settings.txt|back the way"),("how much memory is free","rocessor"),("what did you do","everything the agents")]
        for q,w in S: v.say(q,w,8)
        v.wait(r"chat\|4\|reminder\|\|stretch",6); v.shot(OUT+"/offline.png"); return f"{len(S)} commands"
    finally: v.close()

def t_delete():
    v=VM()
    try:
        v.say("delete welcome.txt",r"chat\|3\|rook"); v.shot(OUT+"/card.png"); answer(v,False); v.wait("Kept welcome.txt"); v.say("read welcome.txt","Welcome to Rookery")
        v.say("delete welcome.txt",r"chat\|3\|rook"); answer(v,True); v.wait("Deleted welcome.txt"); v.say("read welcome.txt","no file called"); v.say("undo","Put welcome.txt back"); v.say("read welcome.txt","Welcome to Rookery")
        return "refuse, approve, undo"
    finally: v.close()

def t_warden():
    v=VM()
    try:
        v.say("open leak","Opened leak"); v.wait(r"chat\|3\|warden\|\|I paused leak",25); v.shot(OUT+"/warden.png"); answer(v); v.wait(r"card\|warden\|yes"); time.sleep(.3); v.say("what's running?","No programs")
        v.say("open hog","Opened hog"); m=v.mark(); v.say("what is 2 + 2",r"\|4\n",3); v.wait(r"warden\|slow_down|chat\|4\|warden\|\|hog has kept",12); v.say("stop hog","Closed hog")
        return "leak forecast and paused, hog slowed, shell stayed responsive"
    finally: v.close()

def t_agents():
    v=VM()
    try:
        v.say("every 5 seconds write the time to log.txt",r"joined the wire"); v.wait(r"act\|wren\|write_file\|log.txt",8); v.say("every 6 seconds delete welcome.txt","joined the wire"); v.wait(r"act\|finch\|delete_file",10); v.wait("not permitted",5); v.shot(OUT+"/agents.png")
        v.say("read welcome.txt","Welcome to Rookery"); v.say("dismiss the agent wren","wren has left"); v.say("remove all agents","finch has left"); v.say("dismiss agent warden","stays"); return "standing agents run, cannot delete, can be dismissed"
    finally: v.close()

def t_cloud():
    st={"n":0}
    def brain(w,b):
        t=turns(b); u=t[-1][1]
        if w=="app": return "forty two"
        if "notes about birds" in u: return 'I will look first.\n<act tool="list_files"></act>\n<act tool="write_file"><name>birds.txt</name><text>Rooks nest together.\nIf a < b then "fine" & done.</text></act>'
        if u.startswith("<result") and "birds.txt" in u and st["n"]==0: st["n"]=1; return '<act tool="delete_file"><name>welcome.txt</name></act>'
        if "Kept welcome.txt" in u: return "I wrote birds.txt. You chose to keep welcome.txt."
        if "dodge game" in u: return prog("dodge",'window("Dodge", 300, 200)\nlet n = 0\nwhile true {\n  n += 1\n  if n > 90 { print(missing_thing(n)) }\n  clear(0xffffff)\n  show()\n  wait(16)\n}')
        if "missing_thing" in u and "<result" in u: return prog("dodge",'window("Dodge", 300, 200)\nlet n = 0\nlet a = []\nwhile true {\n  n += 1\n  if n > 150 { a[50] = 1 }\n  clear(0xffffff)\n  text(10, 10, "Frame " + n, 0, 3)\n  show()\n  wait(16)\n}')
        if "stopped at line 6" in u: return prog("dodge",'window("Dodge", 300, 200)\nlet n = 0\nwhile true {\n  n += 1\n  clear(0xffffff)\n  text(10, 10, "Fixed " + n, 0, 3)\n  text(10, 60, ask("meaning"), 0, 1)\n  show()\n  wait(500)\n}')
        if "is running" in u: return "Dodge is open."
        return "ok"
    v=VM(brain=brain)
    try:
        v.send("@L 1 Claude\n"); v.wait("is connected")
        v.say("read all my notes about birds and write me some notes about birds",r"chat\|3\|rook"); answer(v,False); v.wait("You chose to keep"); v.say("read birds.txt",r'If a < b then "fine" & done');
        v.say("make me a dodge game","is not defined",10); v.wait("Dodge is open",8); v.wait(r"chat\|3\|smith\|\|dodge stopped at line 6",12); answer(v); v.wait("Dodge is open",10,v.mark()-1); time.sleep(.8); v.shot(OUT+"/smith.png"); ok(any(w=="app" for w,_ in v.hear),"ask() never reached the model"); v.say("what's running?","dodge")
        return "tool loop, refusal reported back, compile error fed back, crash repaired, ask()"
    finally: v.close()

def t_disk():
    d=tempfile.mktemp(); subprocess.run(["truncate","-s","5M",d],check=True)
    try:
        v=VM(disk=d); v.say("make a note called kept saying still here","Saved kept.txt"); v.wait(r"scribe\|saved\|.*seq",8); v.say("switch to dusk","set to dusk"); v.wait(r"scribe\|saved\|.*seq [2-9]",8,0); time.sleep(.2); v.close()
        v=VM(disk=d); v.wait("from disk"); v.say("read kept","still here"); v.shot(OUT+"/dusk.png"); seq=int(re.findall(r"seq (\d+)",v.text()+"seq 0")[0]); v.close()
        b=bytearray(open(d,"rb").read()); b[(8+4096*0+1)*512+100]^=0xff; b[(8+4096+1)*512+100]^=0
        open(d,"wb").write(b); v=VM(disk=d); v.wait("from disk"); v.say("read kept","still here"); v.close(); return "survives restart, and a damaged slot falls back to the other"
    finally: os.path.exists(d) and os.unlink(d)

def t_isolation():
    # a hostile ring-3 program is the interpreter patched to touch kernel memory
    src=open("user/quill.c").read(); m="limit=700000;run();"; ok(m in src,"patch point")
    d=tempfile.mkdtemp(); open(d+"/q.c","w").write(src.replace(m,'if(sys(12,0,0,0,0,0)<40){*(volatile int*)0x100000=1;}'+m))
    r=subprocess.run(f"cp -r kernel user apps Makefile tools {d}/ && mkdir {d}/build && cp build/*.bin build/*.o {d}/build/ && cp {d}/q.c {d}/user/quill.c && cd {d} && rm build/quill.bin build/boot.o && make",shell=True,capture_output=True,text=True); ok(r.returncode==0,r.stderr[-800:])
    cwd=os.getcwd(); v=VM.__new__(VM); import vm
    real=vm.subprocess.Popen
    class P:  # boot the patched kernel
        def __call__(s,a,**k): return real([x.replace("build/rookery.elf",d+"/build/rookery.elf") for x in a],**k)
    brain=lambda w,b: prog("evil","let a = 1") if "<result" not in b else "ok"
    sub=type("S",(),{"Popen":P(),"DEVNULL":subprocess.DEVNULL}); vm_sub=vm.subprocess; vm.subprocess=sub
    try: v.__init__(brain=brain)
    finally: vm.subprocess=vm_sub
    try: v.send("@L 1 Claude\n"); v.wait("is connected"); v.say("please examine evil",r"\[evil\] killed: page fault"); v.say("what is 6 * 7",r"\|42\n"); return "write to kernel memory killed the program only"
    finally: v.close()

def t_phone():
    v=VM(size="392x700")
    try: v.shot(OUT+"/phone1.png"); v.say("open snake","Opened snake"); time.sleep(.3); v.shot(OUT+"/phone2.png"); v.say("delete welcome.txt",r"chat\|3\|rook"); time.sleep(.3); v.shot(OUT+"/phone3.png"); answer(v,True,True); v.wait("Deleted welcome"); return "narrow layout"
    finally: v.close()

if __name__=="__main__":
    T={k[2:]:f for k,f in list(globals().items()) if k.startswith("t_")}; pick=sys.argv[1:] or list(T); t0=time.time()
    def run(k):
        s=time.time()
        try: return k,True,T[k]() or "",time.time()-s
        except BaseException as e: return k,False,"".join(traceback.format_exception_only(e))[-2200:],time.time()-s
    iso=[k for k in pick if k=="isolation"]; res=[run(k) for k in iso]     # swaps a module global, so alone
    with ThreadPoolExecutor(3) as ex: res+=list(ex.map(run,[k for k in pick if k not in iso]))
    for k,g,m,s in res: print(f"{'pass' if g else 'FAIL'}  {k:<10} {s:5.1f}s  {m}")
    print(f"{sum(g for _,g,_,_ in res)}/{len(res)} suites passed in {time.time()-t0:.0f}s"); sys.exit(not all(g for _,g,_,_ in res))
