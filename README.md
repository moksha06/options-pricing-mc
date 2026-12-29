# Option lab 🎲📈

**Monte Carlo option pricing in C++** for PLTR, AVGO and GLD. It prices European options with plain Monte Carlo and American options with Longstaff-Schwartz, checks every price against an exact benchmark, and then compares the model with what the market actually charges.

![Option lab](output/option_lab_preview.png)

> **Why I built this.** I trade PLTR and AVGO options around earnings, and I wanted to know whether I was paying a fair price. Building the pricer myself meant understanding every input, and then I could hold it up against real quotes.

## What I found (quotes from 2026-12-29)

| | 1-year realized volatility | At-the-money implied volatility |
|---|---|---|
| PLTR | 60% | 41% |
| AVGO | 50% | 39% |
| GLD | 30% | 21% |

The market is pricing all three **below** how much they actually moved over the past year. Two readings explain the gap:
- **The market expects calmer prices ahead.** The past year included big earnings swings.
- **Options are cheap compared with history.** For a buyer, the key question becomes whether next year looks more like the last one.

Realized volatility looks backward and implied volatility looks forward, so neither one is "right". The point is to see the gap before paying for an option.

## How it works

| Piece | Method | Checked against |
|---|---|---|
| European options | Monte Carlo, 100,000 paths, antithetic variates | Black-Scholes closed form |
| American options | Longstaff-Schwartz least squares, 50,000 paths, 50 exercise dates, cubic regression | 1,000-step binomial tree |
| Greeks | Bump and reprice on the same random numbers | Smooth, low-noise estimates |

Across all 468 options in the grid (3 tickers × calls and puts × 13 strikes × 6 expiries), the worst gap was **0.027% of spot for European** and **0.32% for American** options. The grid prices in about 40 seconds.

**A bug worth knowing about.** My first American pricer was 35% too high on deep in-the-money options. I was comparing "exercise today" with each simulated path separately, when it should be compared once with the average across all paths. A path-by-path max is always too optimistic. The binomial benchmark caught it, which is exactly why every price has one.

## Run it

```bash
python3 scripts/fetch_market.py      # spot, 1-year realized vol, T-bill rate, and option quotes when Yahoo allows
cmake -S . -B build && cmake --build build
./build/pricer                       # prices the grid -> output/grid.json
python3 scripts/compare_market.py    # model vs market -> output/market_vs_model.json
python3 scripts/build_page.py        # -> output/option_lab.html

./build/pricer --one 100 100 365 0.2 put   # price a single option
```

## Limits

- No dividends: this matters a little for AVGO and not for PLTR or GLD.
- Constant volatility: real markets have a volatility smile, as the implied volatilities across strikes in the page show.
- Learning project, not investment advice.

## Next

- Price with each strike's own implied volatility, to see the smile
- Add the earnings jump: a one-day move on the earnings date, which is how I actually trade PLTR
- Connect to [Rate day](https://github.com/moksha06/fed-rate-day) to price options around Fed meetings
