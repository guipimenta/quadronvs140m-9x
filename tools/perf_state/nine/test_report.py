"""Checks for the display timing format, including wrap and missed presents."""
from pathlib import Path
import struct
import tempfile
import unittest
from report import read_ring, window

class FrameTests(unittest.TestCase):
    def write(self, total, omitted=None, src=16):
        buf=bytearray(32+16*min(total,65536))
        struct.pack_into('<IIQIIII',buf,0,0x394d4954,1,1193180,total+(omitted!=None),total,min(total,65536),16)
        rect=800 | (600<<12) | ((src//16)<<24) | (1<<26) | (1<<28)
        for i in range(total):
            struct.pack_into('<QII',buf,32+16*(i%65536),10*(i+1),i+1+(omitted is not None and i>=omitted),rect)
        with tempfile.TemporaryDirectory() as folder:
            p=Path(folder)/'N9TIME.BIN'
            p.write_bytes(buf)
            return read_ring(p)

    def test_wrap(self):
        data=self.write(66000)
        self.assertEqual(data[1][0][0],4650)
        self.assertEqual(window(data,4655,660000,1193180),(65535,16))
        with self.assertRaises(ValueError):
            window(data,4500,4800,1193180)

    def test_source(self):
        self.assertEqual(window(self.write(5,src=32),10,40,1193180,3),(3,32))

    def test_skipped(self):
        with self.assertRaises(ValueError):
            window(self.write(8,omitted=3),10,80,1193180)

    def test_partial(self):
        with self.assertRaises(ValueError):
            window(self.write(5),0,40,1193180,5)

if __name__=='__main__':
    unittest.main()
