"""Exercise the threshold assignments and block boundaries in the batch test."""
from collections import namedtuple
import unittest

import phase12_batch_report as report

fmt=report.fmt
Row=namedtuple('Batch',fmt.FIELDS)


def sample(i):
    mode=(fmt.ORDER[i%16]+i//16)%4
    base=Row(*([0]*len(fmt.FIELDS)))
    return base._replace(frame=i,frequency=1193180,mode=mode,limit=fmt.LIMITS[mode])


class BatchTest(unittest.TestCase):
    def setUp(self):
        self.samples=[(sample(i),30-sample(i).mode) for i in range(63)]

    def test_assignment(self):
        for r,_ in self.samples:
            report.validate(r)
        self.assertEqual(fmt.ROW.size,len(fmt.FIELDS)*4+8)
        self.assertEqual(len(set(zip(fmt.ORDER,fmt.ORDER[1:]+fmt.ORDER[:1]))),16)

    def test_reject_invalid(self):
        a=self.samples[0][0]
        for rec in (a._replace(faults=1),a._replace(mode=1),a._replace(limit=4096),
                    a._replace(kick_dw=1),a._replace(frequency=0)):
            with self.assertRaises(ValueError):
                report.validate(rec)

    def test_balancing(self):
        stats=list(report.paired(self.samples))
        self.assertEqual([r['blocks'] for r in stats],[3,3,3])
        self.assertEqual([r['faster'] for r in stats],[3,3,3])
        self.assertEqual([r['mean_delta'] for r in stats],[-1,-2,-3])
        with self.assertRaises(ValueError):
            list(report.paired(self.samples[:15]+[self.samples[0]]))

    def test_totals(self):
        rows=list(report.summarize(self.samples,1800000))
        self.assertEqual(sum(r['n'] for r in rows),63)
        self.assertEqual([r['ms'] for r in rows],[30,29,28,27])


if __name__=='__main__':
    unittest.main()
