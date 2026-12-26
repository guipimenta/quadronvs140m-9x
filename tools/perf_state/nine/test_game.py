"""No T61 access. Negative controls on the Nine game launch gates."""
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch
import game

class MockGame:
    def __init__(self):
        self.dll={'d3d8.dll':(5,6),'mesa3d.dll':(8,9)}
        self.paths=[game.GAME+'\\'+n for n in self.dll]

    def util(self,*args,**kwargs):
        if args[0]=='dir':
            return 0, ''.join(n+' 123\n' for n in self.dll)
        if args[0]=='exec':
            return 0, ''.join('loaded '+n+'\n' for n in self.paths)
        raise ValueError('unexpected operation')

    def crc(self,path):
        return self.dll[path.split('\\')[-1]]


class LaunchTest(unittest.TestCase):
    def test_checks(self):
        t=MockGame()
        expected=t.dll.copy()
        with patch.object(game,'signature',side_effect=lambda file: expected[file.name]):
            game.verify(t,'direct16')
            t.dll['d3d8.dll']=(5,42)
            with self.assertRaisesRegex(ValueError,'wrong game DLL'):
                game.verify(t,'direct16')
            del t.dll['d3d8.dll']
            with self.assertRaisesRegex(ValueError,'missing'):
                game.verify(t,'direct16')

    def test_system(self):
        t=MockGame()
        with tempfile.TemporaryDirectory() as d:
            game.loaded(t,'via32',Path(d))
            t.paths[0]=r'C:\WINDOWS\SYSTEM\d3d8.dll'
            with self.assertRaisesRegex(ValueError,'loaded DLL'):
                game.loaded(t,'via32',Path(d))

if __name__=='__main__':
    unittest.main()
