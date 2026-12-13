"""Use simple rate frontiers; no clip or external encoders needed."""
import unittest
from gab8_controls import joint, commands, pinned


def row(score,size):
    return dict(psnr=score,bytes=size)


class CommonIntervals(unittest.TestCase):
    def test_same_interval(self):
        r=joint({'stock':[row(40,200),row(50,400)],
                 'indexed_bounded':[row(40,125),row(50,250)]},
                [row(40,100),row(50,200)],'psnr')
        self.assertEqual(r['range'],[40,50])
        self.assertAlmostEqual(r['stock_minus_bounded_percentage_points'],75)

    def test_disjoint_pairwise_cannot_show_gap_reduction(self):
        r=joint({'stock':[row(40,200),row(44,400)],
                 'indexed_bounded':[row(46,125),row(50,250)]},
                [row(40,100),row(50,200)],'psnr')
        self.assertEqual(r['status'],'no three-way interval')
        self.assertNotIn('stock_minus_bounded_percentage_points',r)
        self.assertEqual(r['pairwise_only']['stock']['range'],[40,44])
        self.assertEqual(r['pairwise_only']['indexed_bounded']['range'],[46,50])

    def test_frozen_operating_points(self):
        plan,rows=pinned()
        self.assertEqual(len(rows),9)
        self.assertEqual(plan['controls'],{'hevc':[4,14],'aom':[1,8]})
        cmd,_=commands('aom',8,plan)
        self.assertEqual(cmd[cmd.index('-cpu-used')+1],3)
        self.assertEqual(cmd[cmd.index('-lag-in-frames')+1],'35')


if __name__=='__main__':
    unittest.main()
