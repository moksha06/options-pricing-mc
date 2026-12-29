// Monte Carlo option pricing under geometric Brownian motion.
//   European: plain Monte Carlo with antithetic variates, checked against Black-Scholes.
//   American: Longstaff-Schwartz least-squares Monte Carlo, checked against a binomial tree.
//   Greeks:   bump-and-reprice with common random numbers (same paths up and down).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace mc {

enum class Kind { Call, Put };

struct Option {
    double spot, strike, years, vol, rate;  // rate and vol are annual, continuously compounded
    Kind kind;
};

struct Estimate { double price, std_error; };

inline double payoff(Kind k, double s, double strike) {
    return k == Kind::Call ? std::max(s - strike, 0.0) : std::max(strike - s, 0.0);
}

// ---------- closed forms used as benchmarks ----------
inline double norm_cdf(double x) { return 0.5 * std::erfc(-x / std::sqrt(2.0)); }
inline double norm_pdf(double x) { return std::exp(-0.5 * x * x) / std::sqrt(2.0 * M_PI); }

inline double black_scholes(const Option& o) {
    const double sq = o.vol * std::sqrt(o.years);
    const double d1 = (std::log(o.spot / o.strike) + (o.rate + 0.5 * o.vol * o.vol) * o.years) / sq;
    const double d2 = d1 - sq, df = std::exp(-o.rate * o.years);
    return o.kind == Kind::Call ? o.spot * norm_cdf(d1) - o.strike * df * norm_cdf(d2)
                                : o.strike * df * norm_cdf(-d2) - o.spot * norm_cdf(-d1);
}

// Cox-Ross-Rubinstein binomial tree with early exercise: the American benchmark.
inline double binomial_american(const Option& o, int steps = 2000) {
    const double dt = o.years / steps, u = std::exp(o.vol * std::sqrt(dt)), d = 1.0 / u;
    const double q = (std::exp(o.rate * dt) - d) / (u - d), df = std::exp(-o.rate * dt);
    std::vector<double> v(steps + 1);
    for (int i = 0; i <= steps; ++i) v[i] = payoff(o.kind, o.spot * std::pow(u, steps - i) * std::pow(d, i), o.strike);
    for (int j = steps - 1; j >= 0; --j)
        for (int i = 0; i <= j; ++i) {
            const double s = o.spot * std::pow(u, j - i) * std::pow(d, i);
            v[i] = std::max(df * (q * v[i] + (1 - q) * v[i + 1]), payoff(o.kind, s, o.strike));
        }
    return v[0];
}

// ---------- shared random numbers ----------
// One matrix of standard normal shocks, reused for every price and bump so that Greeks are smooth.
struct Shocks {
    int paths, steps;  // paths is even: the second half are the antithetic mirrors of the first
    std::vector<double> z;
    Shocks(int paths_, int steps_, unsigned seed) : paths(paths_ + paths_ % 2), steps(steps_), z(size_t(paths) * steps) {
        std::mt19937_64 rng(seed);
        std::normal_distribution<double> n(0.0, 1.0);
        const int half = paths / 2;
        for (int p = 0; p < half; ++p)
            for (int t = 0; t < steps; ++t) {
                const double x = n(rng);
                z[size_t(p) * steps + t] = x;
                z[size_t(p + half) * steps + t] = -x;  // antithetic variate
            }
    }
    double at(int p, int t) const { return z[size_t(p) * steps + t]; }
};

// Simulated price at every step for every path.
inline std::vector<double> simulate(const Option& o, const Shocks& sh) {
    std::vector<double> s(size_t(sh.paths) * (sh.steps + 1));
    const double dt = o.years / sh.steps, drift = (o.rate - 0.5 * o.vol * o.vol) * dt, diff = o.vol * std::sqrt(dt);
    for (int p = 0; p < sh.paths; ++p) {
        double x = o.spot;
        s[size_t(p) * (sh.steps + 1)] = x;
        for (int t = 0; t < sh.steps; ++t) {
            x *= std::exp(drift + diff * sh.at(p, t));
            s[size_t(p) * (sh.steps + 1) + t + 1] = x;
        }
    }
    return s;
}

// ---------- European ----------
inline Estimate european(const Option& o, const Shocks& sh) {
    const auto s = simulate(o, sh);
    const double df = std::exp(-o.rate * o.years);
    const int half = sh.paths / 2;
    // Average each path with its antithetic mirror, then take the mean and standard error of those pairs
    double sum = 0, sum2 = 0;
    for (int p = 0; p < half; ++p) {
        const double a = payoff(o.kind, s[size_t(p) * (sh.steps + 1) + sh.steps], o.strike);
        const double b = payoff(o.kind, s[size_t(p + half) * (sh.steps + 1) + sh.steps], o.strike);
        const double pair = 0.5 * (a + b) * df;
        sum += pair; sum2 += pair * pair;
    }
    const double mean = sum / half, var = std::max(sum2 / half - mean * mean, 0.0);
    return {mean, std::sqrt(var / half)};
}

// ---------- American: Longstaff-Schwartz ----------
// Solve a small least-squares problem (normal equations) for continuation value ~ 1 + x + x^2 + x^3.
inline std::array<double, 4> fit_cubic(const std::vector<double>& x, const std::vector<double>& y) {
    double a[4][5] = {};
    for (size_t i = 0; i < x.size(); ++i) {
        const double b[4] = {1, x[i], x[i] * x[i], x[i] * x[i] * x[i]};
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) a[r][c] += b[r] * b[c];
            a[r][4] += b[r] * y[i];
        }
    }
    for (int c = 0; c < 4; ++c) {  // Gaussian elimination with partial pivoting
        int piv = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(a[r][c]) > std::fabs(a[piv][c])) piv = r;
        for (int k = 0; k < 5; ++k) std::swap(a[c][k], a[piv][k]);
        if (std::fabs(a[c][c]) < 1e-12) return {0, 0, 0, 0};
        for (int r = 0; r < 4; ++r) if (r != c) {
            const double f = a[r][c] / a[c][c];
            for (int k = c; k < 5; ++k) a[r][k] -= f * a[c][k];
        }
    }
    return {a[0][4] / a[0][0], a[1][4] / a[1][1], a[2][4] / a[2][2], a[3][4] / a[3][3]};
}

inline Estimate american(const Option& o, const Shocks& sh) {
    const auto s = simulate(o, sh);
    const int n = sh.steps, W = n + 1;
    const double dt = o.years / n, df = std::exp(-o.rate * dt);
    std::vector<double> cash(sh.paths);  // cash flow of each path, valued at the current step
    for (int p = 0; p < sh.paths; ++p) cash[p] = payoff(o.kind, s[size_t(p) * W + n], o.strike);

    std::vector<double> x, y; std::vector<int> idx;
    for (int t = n - 1; t >= 1; --t) {
        for (auto& c : cash) c *= df;
        x.clear(); y.clear(); idx.clear();
        for (int p = 0; p < sh.paths; ++p) {
            const double st = s[size_t(p) * W + t];
            if (payoff(o.kind, st, o.strike) > 0) {  // regress only on paths that are in the money
                x.push_back(st / o.strike); y.push_back(cash[p]); idx.push_back(p);
            }
        }
        if (x.size() < 8) continue;
        const auto b = fit_cubic(x, y);
        for (size_t i = 0; i < idx.size(); ++i) {
            const double cont = b[0] + b[1] * x[i] + b[2] * x[i] * x[i] + b[3] * x[i] * x[i] * x[i];
            const double ex = payoff(o.kind, s[size_t(idx[i]) * W + t], o.strike);
            if (ex > cont) cash[idx[i]] = ex;  // exercising now beats the expected value of waiting
        }
    }
    double sum = 0, sum2 = 0;
    for (auto c : cash) { const double v = c * df; sum += v; sum2 += v * v; }
    const double mean = sum / sh.paths, var = std::max(sum2 / sh.paths - mean * mean, 0.0);
    // Exercising today is one decision for the whole option, so compare it with the average, not path by path
    const double now = payoff(o.kind, o.spot, o.strike);
    if (now > mean) return {now, 0.0};
    return {mean, std::sqrt(var / sh.paths)};
}

// ---------- Greeks (European, bump and reprice on the same shocks) ----------
struct Greeks { double delta, gamma, vega, theta; };

inline Greeks greeks(Option o, const Shocks& sh) {
    const double h = o.spot * 0.01;
    Option up = o, dn = o; up.spot += h; dn.spot -= h;
    const double p0 = european(o, sh).price, pu = european(up, sh).price, pd = european(dn, sh).price;
    Option vu = o; vu.vol += 0.01;
    Option tt = o; tt.years = std::max(o.years - 1.0 / 365, 1e-6);
    return {(pu - pd) / (2 * h), (pu - 2 * p0 + pd) / (h * h),
            european(vu, sh).price - p0,   // per 1 vol point
            european(tt, sh).price - p0};  // per calendar day
}

}  // namespace mc
