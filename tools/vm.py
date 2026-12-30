"""Drive Rookery in QEMU: keyboard, pointer, serial link, screenshots."""
import subprocess,socket,json,time,os,re,threading,tempfile
SH={'!':'1','@':'2','#':'3','$':'4','%':'5','^':'6','&':'7','*':'8','(':'9',')':'0','_':'minus','+':'equal','{':'bracket_left','}':'bracket_right',':':'semicolon','"':'apostrophe','<':'comma','>':'dot','?':'slash','|':'backslash','~':'grave_accent'}
PL={' ':'spc','\n':'ret','.':'dot',',':'comma','/':'slash',"'":'apostrophe','-':'minus','=':'equal',';':'semicolon','[':'bracket_left',']':'bracket_right','\\':'backslash','`':'grave_accent'}
class VM:
    def __init__(s,disk=None,size="1280x800",brain=None,mem=128,iso=None):
        s.d=tempfile.mkdtemp(); s.log=s.d+"/log"; s.brain=brain; s.hear=[]
        boot=["-cdrom",iso,"-boot","d"] if iso else ["-kernel","build/rookery.elf","-append","video="+size]
        s.p=subprocess.Popen(["qemu-system-i386","-m",str(mem),"-display","none","-serial","file:"+s.log,"-serial",f"unix:{s.d}/link,server,nowait","-qmp",f"unix:{s.d}/qmp,server,nowait","-no-reboot"]+boot+(["-drive",f"file={disk},format=raw,if=ide,index=0"] if disk else []),stderr=subprocess.DEVNULL)
        for _ in range(100):
            try: s.q=socket.socket(socket.AF_UNIX); s.q.connect(s.d+"/qmp"); break
            except OSError: time.sleep(.05)
        s.f=s.q.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities")
        s.l=socket.socket(socket.AF_UNIX); s.l.connect(s.d+"/link"); threading.Thread(target=s._link,daemon=True).start()
        s.wait("ready in",20)
    def cmd(s,c,**a):
        s.f.write(json.dumps({"execute":c,"arguments":a})+"\n"); s.f.flush()
        while True:
            r=json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def text(s): return open(s.log,errors="replace").read()
    def wait(s,pat,t=10,after=0):
        e=time.time()+t
        while time.time()<e:
            m=re.search(pat,s.text()[after:])
            if m: return m
            if s.p.poll() is not None: break
            time.sleep(.03)
        raise AssertionError(f"timed out waiting for {pat!r}; log tail:\n"+s.text()[-1500:])
    def mark(s): return len(s.text())
    def key(s,k): s.cmd("send-key",keys=[{"type":"qcode","data":x} for x in k.split("+")],**{"hold-time":1})
    def type(s,t):
        for c in t:
            k=PL.get(c) or ("shift+"+SH[c] if c in SH else "shift+"+c.lower() if c.isupper() else c); s.key(k); time.sleep(.004)
    def say(s,t,pat=None,to=10): m=s.mark(); s.key("esc"); s.type(t+"\n"); return s.wait(pat,to,m) if pat else None
    def shot(s,f): s.cmd("screendump",filename=os.path.abspath(f),format="png"); time.sleep(.15)
    def send(s,b): s.l.sendall(b if isinstance(b,bytes) else b.encode())
    def click(s,x,y): s.send(f"@P {x} {y} 0\n@P {x} {y} 1\n"); time.sleep(.08); s.send(f"@P {x} {y} 0\n"); time.sleep(.05)
    def _link(s):
        r=s.l.makefile("rb")
        for h in r:
            if h.startswith(b"@Q"):
                _,i,who,n=h.split(); body=r.read(int(n)).decode(); s.hear.append((who.decode(),body))
                if s.brain:
                    a=s.brain(who.decode(),body).encode(); s.send(b"@A %d %d\n"%(int(i),len(a))+a)
            else: s.hear.append(("",h.decode().strip()))
    def close(s): s.p.terminate(); s.p.wait()
