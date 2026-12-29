// Prices a grid of PLTR, AVGO and GLD options and writes output/grid.json for the option lab page.
//
//   ./build/pricer                       price the full grid from data/underlyings.csv
//   ./build/pricer --one S K days vol call|put   price one option and print it
#include "pricer.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace mc;

namespace {
constexpr int kPaths = 100000;      // European paths (half are antithetic mirrors)
constexpr int kAmPaths = 50000;     // American paths
constexpr int kAmSteps = 50;        // exercise dates for Longstaff-Schwartz
const int kStrikes[] = {70, 75, 80, 85, 90, 95, 100, 105, 110, 115, 120, 125, 130};  // % of spot
const int kDays[] = {7, 30, 60, 90, 180, 365};

struct Underlying { std::string ticker; double spot, vol, rate; std::string as_of; };

std::vector<Underlying> read_underlyings(const std::string& path) {
    std::ifstream f(path);
    if (!f) { std::cerr << "Missing " << path << ". Run: python3 scripts/fetch_market.py\n"; std::exit(1); }
    std::vector<Underlying> out; std::string line; std::getline(f, line);  // header
    while (std::getline(f, line)) {
        std::stringstream ss(line); Underlying u; std::string v;
        std::getline(ss, u.ticker, ','); std::getline(ss, v, ','); u.spot = std::stod(v);
        std::getline(ss, v, ','); u.vol = std::stod(v); std::getline(ss, v, ','); u.rate = std::stod(v);
        std::getline(ss, u.as_of, ',');
        while (!u.as_of.empty() && (u.as_of.back() == '\r' || u.as_of.back() == ' ')) u.as_of.pop_back();  // Windows line endings
        out.push_back(u);
    }
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc == 7 && std::string(argv[1]) == "--one") {
        Option o{std::stod(argv[2]), std::stod(argv[3]), std::stod(argv[4]) / 365.0, std::stod(argv[5]), 0.04,
                 std::string(argv[6]) == "put" ? Kind::Put : Kind::Call};
        Shocks eu(kPaths, 1, 42), am(kAmPaths, kAmSteps, 7);
        const auto e = european(o, eu), a = american(o, am);
        const auto g = greeks(o, eu);
        std::printf("European MC  %.4f (+/- %.4f)   Black-Scholes %.4f\n", e.price, e.std_error, black_scholes(o));
        std::printf("American LSM %.4f (+/- %.4f)   Binomial      %.4f\n", a.price, a.std_error, binomial_american(o));
        std::printf("Delta %.4f  Gamma %.5f  Vega %.4f  Theta/day %.4f\n", g.delta, g.gamma, g.vega, g.theta);
        return 0;
    }

    const auto unders = read_underlyings("data/underlyings.csv");
    Shocks eu(kPaths, 1, 42), am(kAmPaths, kAmSteps, 7);  // one set of shocks for the whole grid
    const auto t0 = std::chrono::steady_clock::now();

    std::ofstream js("output/grid.json");
    js << "{\n\"paths\":" << kPaths << ",\"american_paths\":" << kAmPaths << ",\"american_steps\":" << kAmSteps
       << ",\n\"underlyings\":[";
    for (size_t i = 0; i < unders.size(); ++i)
        js << (i ? "," : "") << "{\"ticker\":\"" << unders[i].ticker << "\",\"spot\":" << unders[i].spot
           << ",\"vol\":" << unders[i].vol << ",\"rate\":" << unders[i].rate << ",\"as_of\":\"" << unders[i].as_of << "\"}";
    js << "],\n\"options\":[\n";

    double worst_eu = 0, worst_am = 0; int n = 0;
    for (const auto& u : unders)
        for (Kind k : {Kind::Call, Kind::Put})
            for (int pct : kStrikes)
                for (int d : kDays) {
                    Option o{u.spot, u.spot * pct / 100.0, d / 365.0, u.vol, u.rate, k};
                    const auto e = european(o, eu), a = american(o, am);
                    const auto g = greeks(o, eu);
                    const double bs = black_scholes(o), bin = binomial_american(o, 1000);
                    // Error relative to the benchmark, as a share of spot, to compare across tickers
                    worst_eu = std::max(worst_eu, std::fabs(e.price - bs) / u.spot);
                    worst_am = std::max(worst_am, std::fabs(a.price - bin) / u.spot);
                    char buf[512];
                    std::snprintf(buf, sizeof buf,
                        "%s{\"t\":\"%s\",\"k\":\"%s\",\"pct\":%d,\"days\":%d,\"eu\":%.4f,\"eu_se\":%.4f,\"bs\":%.4f,"
                        "\"am\":%.4f,\"am_se\":%.4f,\"bin\":%.4f,\"delta\":%.4f,\"gamma\":%.6f,\"vega\":%.4f,\"theta\":%.4f}\n",
                        n++ ? "," : "", u.ticker.c_str(), k == Kind::Call ? "call" : "put", pct, d,
                        e.price, e.std_error, bs, a.price, a.std_error, bin, g.delta, g.gamma, g.vega, g.theta);
                    js << buf;
                }
    js << "],\n\"convergence\":[";
    // How the European estimate settles as paths increase (first underlying, at-the-money 90-day call)
    const auto& u0 = unders.front();
    Option atm{u0.spot, u0.spot, 90 / 365.0, u0.vol, u0.rate, Kind::Call};
    int first = 1;
    for (int p : {500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000}) {
        Shocks sh(p, 1, 99);
        const auto e = european(atm, sh);
        js << (first ? "" : ",") << "{\"paths\":" << p << ",\"price\":" << e.price << ",\"se\":" << e.std_error << "}";
        first = 0;
    }
    js << "],\"convergence_bs\":" << black_scholes(atm) << ",\"convergence_ticker\":\"" << u0.ticker << "\"";
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    js << ",\n\"check\":{\"worst_european_error_pct_of_spot\":" << worst_eu * 100
       << ",\"worst_american_error_pct_of_spot\":" << worst_am * 100 << ",\"seconds\":" << secs << "}}\n";
    std::printf("Priced %d options in %.1fs. Worst error vs benchmark: European %.3f%% of spot, American %.3f%% of spot.\n",
                n, secs, worst_eu * 100, worst_am * 100);
    return 0;
}
