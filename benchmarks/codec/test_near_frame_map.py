"""Exercise GAL8 framing and interval parsing without any codec binaries."""
import struct
import tempfile
from pathlib import Path
import unittest
import zlib

from near_frame_map import parse, ledger_stats


def fixture():
    header = b'GAL\x08'+struct.pack('<HH',16,16)+b'\x05\0\0\x02'
    data = header+struct.pack('<I',zlib.crc32(header))
    for i in range(5):
        # Second packet begins with the upper quartile: span=4.
        body = (b'\0\xd0' if i==1 else b'\0\0')+bytes(i+3)
        data += struct.pack('<II',len(body),zlib.crc32(body))+body
    return data


class FrameMapTest(unittest.TestCase):
    def test_accounting(self):
        raw = fixture()
        with tempfile.TemporaryDirectory() as d:
            path = Path(d)/'packet.x'
            path.write_bytes(raw)
            _,item = parse(path)
            self.assertEqual(item['anchor_display_indices'],[0,4])
            point = dict(bytes=len(raw),q=2,frame_sse_peak=[[0,0],[1,1],[1,1],[1,1],[0,0]])
            stats = ledger_stats(item,point,[16,16,5])
            self.assertEqual(stats['anchor_payload'],11)
            self.assertEqual(stats['interior_payload'],24)
            self.assertEqual(stats['framing'],56)
            point['frame_sse_peak'][-1]=[1,1]
            with self.assertRaises(ValueError):
                ledger_stats(item,point,[16,16,5])
            for bad in (raw[:-1],raw+b'X',raw[:12]+bytes(4)+raw[16:],raw[:-1]+b'X'):
                path.write_bytes(bad)
                with self.assertRaises(ValueError):
                    parse(path)


if __name__ == '__main__':
    unittest.main()
