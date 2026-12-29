"""Downloads the inputs the pricer needs and, when Yahoo allows it, real option prices to compare with.

Writes:
  data/underlyings.csv   ticker, last close, 1-year realized volatility, risk-free rate, date
  data/market_chain.csv  (optional) quoted prices for a few expiries, to compare model vs market
"""
import csv, http.cookiejar, json, math, os, time, urllib.request
from datetime import date, datetime, timezone

TICKERS = ["PLTR", "AVGO", "GLD"]
UA = {"User-Agent": "Mozilla/5.0"}
os.makedirs("data", exist_ok=True)
jar = http.cookiejar.CookieJar()
opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar))


def get(url, tries=4):
    for i in range(tries):
        try:
            with opener.open(urllib.request.Request(url, headers=UA), timeout=60) as r:
                return r.read().decode()
        except Exception as e:  # noqa: BLE001 - retry any network error
            last = e
            time.sleep(2 * (i + 1))
    raise RuntimeError(f"Could not download {url}: {last}")


def closes(ticker, rng="2y"):
    j = json.loads(get(f"https://query1.finance.yahoo.com/v8/finance/chart/{ticker}?range={rng}&interval=1d"))
    r = j["chart"]["result"][0]
    c = r["indicators"]["adjclose"][0]["adjclose"] if "adjclose" in r["indicators"] else r["indicators"]["quote"][0]["close"]
    return [(datetime.fromtimestamp(t, timezone.utc).date(), x) for t, x in zip(r["timestamp"], c) if x]


def realized_vol(series, days=252):
    px = [x for _, x in series][-(days + 1):]
    rets = [math.log(b / a) for a, b in zip(px, px[1:])]
    m = sum(rets) / len(rets)
    return math.sqrt(sum((x - m) ** 2 for x in rets) / (len(rets) - 1) * 252)


# Risk-free rate: the 13-week Treasury bill yield (^IRX, in percent)
rate = closes("^IRX", "1mo")[-1][1] / 100

rows = []
for t in TICKERS:
    s = closes(t)
    rows.append([t, round(s[-1][1], 4), round(realized_vol(s), 4), round(rate, 4), s[-1][0].isoformat()])
    print(f"{t}: spot {s[-1][1]:.2f}, 1y realized vol {realized_vol(s):.1%}")
with open("data/underlyings.csv", "w", newline="") as f:
    csv.writer(f).writerows([["ticker", "spot", "vol", "rate", "as_of"], *rows])

# Optional: quoted option prices. Yahoo needs a cookie and a 'crumb' token and sometimes refuses.
try:
    get("https://fc.yahoo.com")
except Exception:  # noqa: BLE001 - this page returns an error but still sets the cookie
    pass
try:
    crumb = get("https://query2.finance.yahoo.com/v1/test/getcrumb")
    out = [["ticker", "expiry", "days", "kind", "strike", "bid", "ask", "last", "implied_vol"]]
    for t in TICKERS:
        base = f"https://query2.finance.yahoo.com/v7/finance/options/{t}?crumb={crumb}"
        exps = json.loads(get(base))["optionChain"]["result"][0]["expirationDates"]
        for e in exps[:6]:
            r = json.loads(get(base + f"&date={e}"))["optionChain"]["result"][0]["options"][0]
            d = (datetime.fromtimestamp(e, timezone.utc).date() - date.today()).days
            for kind in ("calls", "puts"):
                for o in r[kind]:
                    out.append([t, datetime.fromtimestamp(e, timezone.utc).date(), d, kind[:-1], o["strike"],
                                o.get("bid"), o.get("ask"), o.get("lastPrice"), o.get("impliedVolatility")])
    with open("data/market_chain.csv", "w", newline="") as f:
        csv.writer(f).writerows(out)
    print(f"Saved {len(out) - 1} quoted options to data/market_chain.csv")
except Exception as e:  # noqa: BLE001 - optional step
    print(f"Skipped market option prices ({e}). The model still runs.")
