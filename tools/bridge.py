"""Connect a Rookery virtual machine to Claude.

The agent loop, the tools and the permissions all live in the kernel. This only carries text: the
kernel sends a conversation over its second serial port, this asks Claude and sends the words back.

    pip install anthropic
    python3 tools/bridge.py            # while `make run` is running

Sign in first with `ant auth login`, or set ANTHROPIC_API_KEY.
"""
import socket,sys,threading,time,unicodedata
import anthropic
MODEL="claude-opus-5-6"
MAP=str.maketrans({"\u2018":"'","\u2019":"'","\u201c":'"',"\u201d":'"',"\u2013":"-","\u2014":"-","\u2026":"...","\u00a0":" ","\u2022":"-","\u00d7":"x"})
def ascii_(s): return "".join(c if c in "\n\t" or " "<=c<="~" else "" if unicodedata.combining(c) else "?" for c in unicodedata.normalize("NFKD",s.translate(MAP)))
def turns(b):
    out=[];i=0
    while i<len(b):
        j=b.index(b"\n",i); r,n=b[i:j].split(); n=int(n); out.append((r.decode(),b[j+1:j+1+n].decode())); i=j+2+n
    return out
def to_request(body):
    system="";msgs=[]
    for r,t in turns(body):
        if r=="S": system=t; continue
        role="assistant" if r=="A" else "user"
        if msgs and msgs[-1]["role"]==role: msgs[-1]["content"]+="\n"+t
        else: msgs.append({"role":role,"content":t})
    while msgs and msgs[0]["role"]=="assistant": msgs.pop(0)
    return system,msgs
def ask(client,who,body):
    system,msgs=to_request(body)
    # `fallbacks` lets the API retry on another model if this one declines a request
    with client.beta.messages.stream(model=MODEL,max_tokens=32000,system=system,messages=msgs,thinking={"type":"adaptive"},
            output_config={"effort":"low" if who=="app" else "medium"},cache_control={"type":"ephemeral"},betas=["server-side-fallback-2026-07-01"],fallbacks="default") as s:
        r=s.get_final_message()
    if r.stop_reason=="refusal": raise RuntimeError("Claude declined this request.")
    if r.stop_reason=="max_tokens": raise RuntimeError("The answer was too long and was cut off.")
    return "".join(b.text for b in r.content if b.type=="text")
def serve(path,client):
    s=socket.socket(socket.AF_UNIX); s.connect(path); lock=threading.Lock()
    def send(b):
        with lock:
            for i in range(0,len(b),1024): s.sendall(b[i:i+1024])
    def work(i,who,body):
        try: k,t="A",ask(client,who,body)
        except anthropic.AuthenticationError: k,t="E","Claude did not accept the sign-in. Check the bridge's credentials."
        except anthropic.RateLimitError: k,t="E","Claude's rate limit was reached. Try again in a minute."
        except anthropic.APIConnectionError: k,t="E","Claude could not be reached from the host."
        except anthropic.APIStatusError as e: k,t="E",f"Claude returned an error ({e.status_code})."
        except Exception as e: k,t="E",str(e)
        t=ascii_(t).encode() or b"(empty answer)"; print(f"[{who}] {'answered' if k=='A' else 'error'}, {len(t)} bytes"); send(b"@%s %d %d\n"%(k.encode(),i,len(t))+t)
    off=-time.altzone if time.localtime().tm_isdst else -time.timezone
    send(b"\n@T %d\n@L 1 Claude\n"%(time.time()+off)); print("connected"); r=s.makefile("rb")
    for h in r:
        if h.startswith(b"@Q"):
            _,i,who,n=h.split(); threading.Thread(target=work,args=(int(i),who.decode(),r.read(int(n))),daemon=True).start()
    print("the machine has stopped")
if __name__=="__main__": serve(sys.argv[1] if len(sys.argv)>1 else "build/link.sock",anthropic.Anthropic())
