"""No external encodes, source downloads or timing dependence."""
from copy import deepcopy
import math
import unittest

import heldout_av2 as h
from heldout_av2_inputs import crop_window, FRAME, PARENT_W, PARENT_H, START


class AV2Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.plan = h.load_plan()
        cls.report = dict(plan_sha256=h.PLAN_SHA, binary_sha256={**h.verified_digests(cls.plan),'ffmpeg':'a'*64},
                          pinned_binaries=True,cases={})
        for name,spec in cls.plan['cases'].items():
            doc = dict(raw_sha256=spec['raw_sha256'],fps=spec['fps'],points=[])
            meta = dict(width=h.W,height=h.H,frames=h.N,fps=spec['fps'])
            for c,q in h.schedule(cls.plan):
                enc,dec = h.commands(c,q,meta)
                peak = q if c == 'x' else q//4
                sse = h.N*peak**2
                doc['points'].append(dict(encoder=c,q=q,encode=enc,decode=dec,decoded_sha256='b'*64,
                                          encoded_sha256='c'*64, peak=peak,sse=sse,status='ok',
                                          frame_sse_peak=[[peak**2,peak]]*h.N,bytes=1000-peak*10+(c=='x')*50,
                                          psnr=10*math.log10(255**2*h.SAMPLES/sse),ssim=1-peak/100))
            doc['comparisons'] = h.comparisons(doc['points'])
            cls.report['cases'][name] = doc

    def test_canonical_window(self):
        raw = bytearray(24*FRAME)
        x, y = (PARENT_W-h.W)//2, (PARENT_H-h.H)//2
        raw[START*FRAME+y*PARENT_W+x] = 8
        src_v = (START+h.N-1)*FRAME+PARENT_W*PARENT_H*5//4
        raw[src_v + ((y+h.H)//2-1)*(PARENT_W//2)+(x+h.W)//2-1] = 17
        cropped = crop_window(raw)
        self.assertEqual(len(cropped),92160)
        self.assertEqual((cropped[0],cropped[-1],sum(cropped)),(8,17,25))
        self.assertEqual(h.audit(bytes(h.SAMPLES),cropped)['sse'],8**2+17**2)
        with self.assertRaises(ValueError):
            crop_window(raw[:-1])

    def test_report_and_flags(self):
        h.validate(self.plan,self.report)
        doc = next(iter(self.report['cases'].values()))
        self.assertGreater(doc['comparisons']['primary']['psnr']['x_rate_delta_pct'],0)
        enc = doc['points'][3]['encode']
        for flag in ('--threads=1','--end-usage=q','--cpu-used=9','--qp=4','--obu'):
            self.assertIn(flag,enc)
        self.assertNotIn('--lossless=1',enc)

    def test_timeout_and_nonoverlap(self):
        rows = deepcopy(next(iter(self.report['cases'].values()))['points'])
        rows[2].update(status='timeout',stage='encode')
        val = h.comparisons(rows)
        self.assertEqual(val['sensitivity']['status'],'incomplete; unranked')
        self.assertIn('psnr',val['primary'])
        for row in rows[3:]:
            row['psnr']-=60
        self.assertEqual(h.comparisons(rows)['primary']['psnr']['status'],'no shared interval')
        rows[-1].update(status='timeout',stage='guard')
        self.assertEqual(h.comparisons(rows)['primary']['status'],'incomplete; unranked')

    def test_rejects_mutation(self):
        for change in (lambda d:d['points'].pop(),lambda d:d['points'][0].update(peak=2),
                       lambda d:d['points'][0].update(q=7),lambda d:d['points'][3].update(psnr=5),
                       lambda d:d['points'][3]['encode'].append('--lossless=1'),
                       lambda d:d.update(comparisons={}),lambda d:d.update(raw_sha256='d'*64)):
            other = deepcopy(self.report)
            change(next(iter(other['cases'].values())))
            with self.assertRaises(ValueError):
                h.validate(self.plan,other)


if __name__ == '__main__':
    unittest.main()
