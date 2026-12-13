"""Generated lower-triangular fixtures. No QPLIB file is accessed here."""
from decimal import Decimal as D
from io import StringIO

from qplib_io import Problem


def toy(kind, exact=True):
    diagonal = kind == "DCL"
    general = kind != "CCB"
    m = int(general)
    row = dict(id="toy_"+kind, type=kind, n=2, m=m, lower_hessian_nnz=2 if diagonal else 3,
               jacobian_nnz=2*m, point_objective="1")
    h = "2\n1 1 2\n2 2 2\n-2\n" if diagonal else "3\n1 1 2\n2 1 2\n2 2 2\n-3\n"
    a = "2\n1 1 1\n1 2 1\n" if general else ""
    b = "0\n0\n4\n0\n" if general else ""
    text = row["id"]+"\n"+kind+"\nminimize\n2 # n\n"+("1\n" if general else "")
    text += h+"0\n1\n"+a+"1.79769313486232E+308\n"+b+"0\n0\n2\n0\n"
    text += "0\n0\n"*(2+m)+"0\n0\n"
    p = Problem(StringIO(text), row)
    # A deliberately worse feasible point, or a near-infeasible decimal
    # that rounds to the same binary64 vector.
    rx = "2" if exact else "2.0000000000000000000000000001"
    ref, upper = p.reference(StringIO("objvar 1\nx2 "+rx+"\nx3 2\n"))
    if ref["exactly_feasible"] != exact or (exact and upper != D(1)):
        raise ValueError("reference bound handling failed")
    optimum = D(-1 if diagonal else -2)
    value, violation, lower = p.check([D(1), D(1)], [D(0)]*(m+2))
    if value != optimum or violation or lower != optimum:
        raise ValueError("bad exact bound")
    matrix, a, (q, l, u, c, _) = p.arrays()
    if matrix[0, 1] != (0 if diagonal else 1) or matrix[1, 0] != matrix[0, 1]:
        raise ValueError("unexpected symmetric Hessian")
    return p, ref, upper


if __name__ == "__main__":
    for family in ("DCL", "CCL", "CCB"):
        for feasible in (True, False):
            toy(family, feasible)
    print("Exact, rounded-infeasible, one-sided and off-diagonal fixtures passed.")
