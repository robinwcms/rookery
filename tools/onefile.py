"""Pack the web version into one HTML file that runs by opening it, with no server and no Claude."""
import base64
b=lambda p:base64.b64encode(open(p,"rb").read()).decode()
s=open("web/index.html").read(); js=open("web/v86.js").read().replace("</script","<\\/script")
tag='<script src="v86.js"></script>'; assert s.count(tag)==1
pack='<script>window.PACK={wasm:"%s",kernel:"%s"}</script>'%(b("web/v86.wasm"),b("build/rookery.elf"))
lic="<!-- v86, embedded below:\n"+open("web/v86-license.txt").read().replace("--","- -")+"-->"
open("build/rookery.html","w").write(s.replace(tag,lic+pack+"<script>"+js+"</script>"))
