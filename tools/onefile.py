"""Pack the web version into one HTML file that runs by opening it, with no server and no Claude."""
import base64
import os

os.makedirs("build", exist_ok=True)
KERNEL = next(p for p in ("build/rookery.elf", "web/rookery.bin") if os.path.exists(p))
b=lambda p:base64.b64encode(open(p,"rb").read()).decode()
s=open("web/index.html").read(); js=open("web/v86.js").read().replace("</script","<\\/script")
tag='<script src="v86.js"></script>'; assert s.count(tag)==1
pack='<script>window.PACK={wasm:"%s",kernel:"%s"}</script>'%(b("web/v86.wasm"),b(KERNEL))
lic="<!-- v86, embedded below:\n"+open("web/v86-license.txt").read().replace("--","- -")+"-->"
open("build/rookery.html","w").write(s.replace(tag,lic+pack+"<script>"+js+"</script>"))
