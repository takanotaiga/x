"""No encoders required. Check the contract against the preserved results."""
from copy import deepcopy
import json
from pathlib import Path
import struct
import unittest
import zlib

from gab8_check import check_index,load_plan,validate


class IndexedAnchorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.plan=load_plan()
        path=Path(__file__).resolve().parent/'evidence'/'gab8-results.json'
        cls.doc=json.loads(path.read_text())

    def test_report(self):
        validate(self.plan,self.doc)
        seeks=sum(len(p.get('verified_seeks',[])) for c in self.doc['cases'].values() for p in c['points'])
        self.assertEqual(seeks,144)
        self.assertEqual(self.doc['cases']['development']['comparisons']['indexed_exact']['primary']
                         ['psnr']['status'],'no shared interval')

    def test_rejects_mutations(self):
        for mutation in (
                lambda r:r['points'].pop(),
                lambda r:r['points'][2].update(peak=4),
                lambda r:r['points'][2]['verified_seeks'].pop(),
                lambda r:r['points'][1].update(sibling_corruption_isolated=False),
                lambda r:r['points'][3].update(psnr=500),
                lambda r:r['points'][5]['chunk_offsets'].__setitem__(0,0),
                lambda r:r['points'][0].update(repeat_encode_identical=False),
                lambda r:r['points'][1].update(portable_decode_identical=False),
                lambda r:r.update(comparisons={})):
            other=deepcopy(self.doc)
            mutation(other['cases']['validation'])
            with self.assertRaises(ValueError):
                validate(self.plan,other)

    def test_frame_index(self):
        # Framing fixture only, not a decodable range-coded picture.
        payload=bytes(5)
        group=(struct.pack('<II',len(payload),zlib.crc32(payload))+payload)*6
        start=44
        offsets=[start,start+len(group),start+2*len(group)]
        header=b'GAB8'+struct.pack('<9I',256,144,12,1,1,6,*offsets)
        stream=header+struct.pack('<I',zlib.crc32(header))+group+group
        self.assertEqual(check_index(stream,1,1),offsets)
        for bad in (stream[:-1],stream+b'a',stream[:40]+bytes(4)+stream[44:],stream[:-1]+b'X'):
            with self.assertRaises(ValueError):
                check_index(bad,1,1)


if __name__=='__main__':
    unittest.main()
