"""Puts output/grid.json and output/market_vs_model.json into web/template.html -> output/option_lab.html."""
import json, os
grid = open("output/grid.json").read()
market = open("output/market_vs_model.json").read() if os.path.exists("output/market_vs_model.json") else "null"
html = open("web/template.html").read().replace("__GRID__", grid).replace("__MARKET__", market)
open("output/option_lab.html", "w").write(html)
print("Wrote output/option_lab.html")
