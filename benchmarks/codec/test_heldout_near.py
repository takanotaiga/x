"""Regression checks for the fixed bounded-error protocol; no downloads."""
from copy import deepcopy
import hashlib
import math
import unittest
import tempfile
from pathlib import Path

import heldout_near as h
from heldout_near_inputs import stress


class TestHeldoutNear(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.plan = h.load_plan()
        cls.report = dict(plan_sha256=h.PLAN_SHA, model=h.MODEL, cases={},
                          binary_sha256={k:'b'*64 for k in
                                         ('ffmpeg','ffprobe','X','vmaf','vvencapp','vvdecapp')})
        for name, digest in cls.plan['case_i420_sha256'].items():
            src = name if name in cls.plan['sources'] else name.rsplit('-', 1)[0]
            case = dict(raw_sha256=digest, fps=cls.plan['sources'][src]['fps'], points=[])
            for c in h.CODECS:
                for i, q in enumerate(cls.plan['ladder'][c]):
                    peak = i+1
                    sse = h.N*peak**2
                    case['points'].append(dict(
                        encoder=c, q=q, decoded_sha256='a'*64, encoded_sha256='b'*64,
                        frame_sse_peak=[[peak**2,peak]]*h.N, peak=peak, sse=sse,
                        psnr=10*math.log10(255**2*h.FRAME*h.N/sse), ssim=1-i/10,
                        vmaf=100, bytes=(1100 if c=='x' else 1000)-i*100))
            case['comparisons'] = h.compare(case['points'])
            cls.report['cases'][name] = case

    def test_synthetic_pin(self):
        self.assertEqual(hashlib.sha256(stress()).hexdigest(),
                         self.plan['case_i420_sha256']['seeded_stress'])

    def test_chroma_violation_on_final_frame(self):
        n = h.FRAME * h.N
        reference = bytes(n)
        data = bytes(n-1)+b'\x02'
        with self.assertRaises(ValueError):
            h.audit(reference, data, 1)
        result = h.audit(reference, data, 2)
        self.assertEqual(result['frame_sse_peak'][-1], [4,2])
        self.assertEqual(result['sse'], 4)

    def test_no_vmaf_interval_and_preserve_losses(self):
        h.validate(self.plan, self.report)
        val = self.report['cases']['seeded_stress']['comparisons']['primary']['aom']
        self.assertEqual(val['vmaf']['status'], 'no shared interval')
        self.assertGreater(val['psnr']['x_rate_delta_pct'], 0)

    def test_split_and_link(self):
        core, other = h.split_reports(self.plan, deepcopy(self.report), True)
        partial, absent = h.split_reports(self.plan, self.report, False)
        self.assertEqual(partial, core)
        self.assertIsNone(absent)
        with tempfile.TemporaryDirectory() as folder:
            p, q = Path(folder)/'a.json', Path(folder)/'b.json'
            h.put(p, core)
            other['primary_file_sha256'] = h.sha(p)
            h.put(q, other)
            h.verify_reports(self.plan, p, q)
            h.verify_reports(self.plan, p)
            other['cases']['seeded_stress']['points'].pop()
            h.put(q, other)
            with self.assertRaises(ValueError):
                h.verify_reports(self.plan, p, q)
            other['primary_file_sha256'] = 'c'*64
            h.put(q, other)
            with self.assertRaises(ValueError):
                h.verify_reports(self.plan, p, q)

    def test_reject_changes(self):
        def rows(doc):
            return doc['cases']['seeded_stress']['points']
        mutations = [
            lambda d: d['cases'].pop('seeded_stress'),
            lambda d: rows(d).pop(),
            lambda d: rows(d)[0].update(q=2),
            lambda d: rows(d)[0].update(peak=2),
            lambda d: rows(d)[0].update(psnr=100),
            lambda d: rows(d)[0].update(sse=0),
            lambda d: rows(d)[0].update(bytes=0),
            lambda d: rows(d)[0].update(decoded_sha256='bad'),
            lambda d: d['cases']['seeded_stress'].update(fps='25/1'),
            lambda d: d['cases']['seeded_stress'].update(comparisons={}),
        ]
        for mutation in mutations:
            report = deepcopy(self.report)
            mutation(report)
            with self.assertRaises(ValueError):
                h.validate(self.plan, report)

    def test_commands(self):
        meta = dict(width=640,height=360,frames=12,fps='60/1')
        self.assertIn('encode-near-mix', h.commands('x', 1, meta)[0])
        hevc = h.commands('hevc',0,meta)[0]
        self.assertEqual(hevc[hevc.index('-crf')+1],0)
        self.assertNotIn('lossless=1',' '.join(map(str,hevc)))
        aom = h.commands('aom',1,meta)[0]
        self.assertEqual(aom[aom.index('-cpu-used')+1],3)
        self.assertEqual(aom[aom.index('-lag-in-frames')+1],'35')
        self.assertIn('veryslow',h.commands('x264',1,meta)[0])
        self.assertEqual(h.commands('vvc',0,meta)[1][0],'vvdecapp')


if __name__ == '__main__':
    unittest.main()
