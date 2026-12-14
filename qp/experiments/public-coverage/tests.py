"""Data-independent exact gate, admission and refusal tests."""
from fractions import Fraction as F
from random import Random
import unittest
import numpy as np
from scipy.sparse import csr_matrix

from exact import Audit, PSD, product, sparse
from inventory import graph_format


def case(p, a, q, l, u, c=0, ref=0):
    return (csr_matrix(p), csr_matrix(a), np.array(q), np.array(l), np.array(u), c, F(ref))


class Tests(unittest.TestCase):
    def test_psd(self):
        for h in ([[0, 1], [1, 0]], [[1, 2], [2, 1]], [[-1]]):
            self.assertFalse(PSD(sparse(csr_matrix(h))).valid)
        h = PSD(sparse(csr_matrix([[1, 1], [1, 1]])))
        self.assertTrue(h.valid)
        self.assertIsNone(h.correction([F(1), F(0)]))
        self.assertEqual(h.correction([F(1), F(1)]), F(1, 2))

    def test_schur(self):
        # Include singular cases and zero pivots between nonzero ones.
        rng = Random(1306)
        for n in range(2, 12):
            b = np.array([[rng.randrange(-7, 8)/8 for _ in range(n)]
                          for _ in range(n)])
            for rank in (n, n-1, n//2, 1, 0):
                b[:, 1 if rank < n else 0] *= int(rank == n)
                p = sparse(csr_matrix(b[:rank].T@b[:rank]))
                x = [F(rng.randrange(-9, 10), 16) for _ in p]
                g = product(p, x)
                self.assertEqual(PSD(p).correction(g), sum(a*b for a, b in zip(x, g))/2)

    def test_offset(self):
        # Gap above threshold after offset; would pass if offset ignored.
        a = Audit(case([[1]], [[1]], [-1024], [-np.inf], [2048], 524288))
        out = a.check([F(1024)+F(1, 512)], [F(0)])
        self.assertEqual(out["objective"], 2**-19)
        self.assertIn("wide", out["failed"])
        self.assertEqual(out["via"], "range")
        self.assertTrue(a.check([F(1024)], [F(0)])["pass_all"])
        self.assertIn("missing_endpoint", a.check([F(1024)], [F(-1, 2**40)])["failed"])

    def test_exact(self):
        a = Audit(case([[0]], [[-2]], [1], [-np.inf], [-1]))
        good = a.check([F(1, 2)], [F(1, 2)])
        self.assertTrue(good["exact_kkt"] and good["pass_all"])
        bad = a.check([F(1, 2)-F(1, 2**40)], [F(1, 2)])
        self.assertTrue(bad["numeric"] and not bad["exact_feasible"])
        small = a.check([F(1, 2)], [F(1, 2)-F(1, 2**40)])
        self.assertEqual(small["via"], "singleton")
        self.assertTrue(small["pass_all"])
        other = a.check([F(1, 2)], [F(1, 2)+F(1, 2**40)])
        self.assertIn("no_lower", other["failed"])

    def test_graph(self):
        d = case([[1, 0], [0, 1]], [[1, -1], [0, 1], [1, 0]],
                 [0, 0], [0, -1, -1], [0, 1, 1])
        self.assertEqual(graph_format(d), ([], [2, 1]))
        bad = case([[1]], [[1]], [1], [0], [0])
        self.assertEqual(graph_format(bad)[0], ["equality", "boxes"])


if __name__ == "__main__":
    unittest.main()
