"""split.py ALL.BIN DIR: the pictures of d8feat.exe as single files"""
import sys
from pathlib import Path
b=Path(sys.argv[1]).read_bytes(); d=Path(sys.argv[2]); d.mkdir(exist_ok=True,parents=True); n=16+262144
assert len(b)%n==0,len(b)
for i in range(0,len(b),n): (d/(b[i:i+16].rstrip(b'\0').decode()+'.raw')).write_bytes(b[i+16:i+n])
print(len(b)//n,'pictures')
