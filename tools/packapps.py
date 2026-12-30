import struct,glob,os
o=b""
for f in sorted(glob.glob("apps/*")):
    d=open(f,"rb").read(); assert all(b<127 for b in d),f; o+=os.path.basename(f).encode()+b"\0"+struct.pack("<I",len(d))+d
open("build/apps.bin","wb").write(o+b"\0")
