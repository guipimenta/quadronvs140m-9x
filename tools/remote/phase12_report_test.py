"""Sanity checks on the paired test, including complete-block exclusions."""
import unittest

import phase12_report as profile


def sample(i):
    row = profile.Row(*([0]*len(profile.fmt.FIELDS)))
    mode = profile.ORDER[i%16] ^ ((i//16)&1)
    return row._replace(frame=i,mode=mode,frequency=1193180,width=640,height=480,
                       draws=1,fifo=1,packets=1,eligible=int(bool(mode) or i%61==0),
                       packed=mode,checked=int(i%61==0))


class PairedTest(unittest.TestCase):
    def setUp(self):
        self.rows=[sample(i) for i in range(80)]
        self.times=[(r,20 if r.mode else 21) for r in self.rows]

    def test_full_blocks(self):
        for row in self.rows:
            profile.validate(row)
        stats,=profile.paired(self.times)
        self.assertEqual(stats,dict(blocks=3,faster=3,delta_ms=-1))
        trimmed,=profile.paired(self.times[:-1])
        self.assertEqual(trimmed['blocks'],2)

    def test_bad_comparison(self):
        bad = [self.rows[0]._replace(errors=1),self.rows[0]._replace(traps=1),
               self.rows[2]._replace(packed=0),self.rows[61]._replace(checked=0),
               self.rows[1]._replace(mode=1), self.rows[2]._replace(eligible=2)]
        for row in bad:
            with self.assertRaises(ValueError):
                profile.validate(row)

    def test_include_checks(self):
        trimmed=list(profile.summarize(self.times,1800000))
        full=list(profile.summarize(self.times,1800000,True))
        self.assertEqual(sum(s['n'] for s in trimmed),78)
        self.assertEqual(sum(s['n'] for s in full),80)
        self.assertEqual(sum(s['checked'] for s in trimmed),2)
        self.assertEqual(full[1]['fps'],50)


if __name__=='__main__':
    unittest.main()
