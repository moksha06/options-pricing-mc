"""Compares quoted option prices (data/market_chain.csv) with the model at 1-year realized volatility.
Writes output/market_vs_model.json for the option lab page."""
import csv, json, math, os, statistics as st

def N(x): return 0.5 * math.erfc(-x / math.sqrt(2))
def bs(S, K, T, v, r, call):
    d1 = (math.log(S / K) + (r + v * v / 2) * T) / (v * math.sqrt(T)); d2 = d1 - v * math.sqrt(T)
    return S * N(d1) - K * math.exp(-r * T) * N(d2) if call else K * math.exp(-r * T) * N(-d2) - S * N(-d1)

grid = json.load(open("output/grid.json"))
U = {u["ticker"]: u for u in grid["underlyings"]}
if not os.path.exists("data/market_chain.csv"):
    raise SystemExit("No data/market_chain.csv: run scripts/fetch_market.py first (market prices are optional).")
rows = []
for r in csv.DictReader(open("data/market_chain.csv")):
    try: bid, ask, iv = float(r["bid"]), float(r["ask"]), float(r["implied_vol"] or 0)
    except ValueError: continue
    u = U[r["ticker"]]; S, K, d = u["spot"], float(r["strike"]), int(r["days"])
    if bid <= 0 or ask <= bid or d < 5 or not 0.8 <= K / S <= 1.2: continue
    mid = (bid + ask) / 2; model = bs(S, K, d / 365, u["vol"], u["rate"], r["kind"] == "call")
    rows.append({"t": r["ticker"], "kind": r["kind"], "expiry": r["expiry"], "days": d, "strike": K,
                 "pct": round(K / S * 100, 1), "mid": round(mid, 3), "model": round(model, 3), "iv": round(iv, 4)})
summary = {}
for t, u in U.items():
    atm = [x["iv"] for x in rows if x["t"] == t and abs(x["pct"] - 100) <= 5 and x["iv"] > 0]
    summary[t] = {"realized_vol": u["vol"], "atm_implied_vol": round(st.median(atm), 4) if atm else None, "n": len(atm)}
json.dump({"summary": summary, "rows": rows}, open("output/market_vs_model.json", "w"))
for t, s in summary.items():
    print(f"{t}: realized {s['realized_vol']:.1%}, at-the-money implied {s['atm_implied_vol']:.1%} ({s['n']} quotes)")
