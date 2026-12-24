"""Layer the reviewed address changes on a disposable sampler HAL.

The sampler and address patches touch adjacent lines. Transplant just the
changed lines from the 3129 control and its address-only build, checking
every anchor. Rendering functions and D3D state blocks stay in the HAL.
"""
from pathlib import Path
import sys
from difflib import SequenceMatcher


def combine(root):
    for name in ('mesa3d.h','mesa3d.c','mesa3d_buffer.c'):
        old = (root/'submit'/name).read_text().splitlines(keepends=True)
        new = (root/'state'/name).read_text().splitlines(keepends=True)
        target = root/'stack'/name
        text = target.read_text()
        for op,i,j,a,b in SequenceMatcher(a=old,b=new,autojunk=False).get_opcodes():
            if op=='equal':
                continue
            # Anchor a pure insertion on an unchanged line on either side.
            if i==j:
                if i and old[i-1].strip() and text.count(old[i-1])==1:
                    i -= 1
                    a -= 1
                else:
                    for width in range(1,5):
                        anchor = ''.join(old[j:j+width])
                        if anchor.strip() and text.count(anchor)==1:
                            j += width
                            b += width
                            break
                    else:
                        raise ValueError(f'{name}: ambiguous insert at {i}')
            before, after = ''.join(old[i:j]), ''.join(new[a:b])
            if not before or text.count(before)!=1:
                raise ValueError(f'{name}: ambiguous patch at {i}')
            text = text.replace(before,after)
        target.write_text(text)


if __name__=='__main__':
    combine(Path(sys.argv[1]))
