// Private stdin protocol for run.py. The driver neither labels nor checks cases.
#include <qp.hpp>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>

using namespace xqp;

static Vec values(int n) {
    Vec v(n);
    for (double& x : v) {
        std::string text;
        if (!(std::cin >> text)) throw std::runtime_error("short input");
        char* end;
        x = std::strtod(text.c_str(), &end);
        if (*end) throw std::runtime_error("malformed input");
    }
    return v;
}
static Csr matrix(int rows, int cols, bool lower) {
    Csr a;
    for (int i = 0; i < rows; ++i) {
        Vec row = values(cols);
        for (int j = 0; j < cols; ++j) {
            if (!row[j] || (lower && j > i)) continue;
            a.col.push_back(j);
            a.val.push_back(row[j]);
        }
        a.ptr.push_back(static_cast<int>(a.val.size()));
    }
    return a;
}
static const char* label(Status status) {
    switch (status) {
        case Status::solved: return "solved";
        case Status::primal_infeasible: return "primal_infeasible";
        case Status::dual_infeasible: return "dual_infeasible";
        case Status::limit: return "limit";
        case Status::numerical: return "numerical";
        case Status::profile_limit: return "profile_limit";
    }
    throw std::runtime_error("unknown solver status");
}
int main() {
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    int n, m, count;
    double tolerance;
    while (std::cin >> n >> m >> count >> tolerance) {
        auto p = matrix(n, n, true);
        auto a = matrix(m, n, false);
        Options options;
        options.abs_tol = options.rel_tol = tolerance;
        Solver solver(p, a, options);
        while (count-- > 0) {
            auto q = values(n);
            auto l = values(m);
            auto u = values(m);
            auto result = solver.solve(q, l, u);
            std::cout << label(result.status);
            for (auto data : {&result.x, &result.y, &result.certificate})
                for (double x : *data) std::cout << ' ' << x;
            std::cout << '\n';
        }
    }
}
