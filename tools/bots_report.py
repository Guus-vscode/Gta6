#!/usr/bin/env python3
# Collects the bot reports into bots/out/summary.txt and a contact sheet.
import os, sys, glob
out = sys.argv[1] if len(sys.argv) > 1 else "bots/out"

def parse(path):
    d = {}
    for line in open(path):
        for tok in line.split():
            if "=" in tok:
                k, v = tok.split("=", 1)
                d[k] = v
    return d

rows = []
for rep in sorted(glob.glob(os.path.join(out, "*.rep"))):
    name = os.path.basename(rep)[:-4]
    d = parse(rep)
    issues, warns = [], []
    if d.get("exit") not in ("0",) or "frames" not in d:
        issues.append("crashed or timed out (exit %s)" % d.get("exit"))
    else:
        num = lambda k: float(d.get(k, "0"))
        if num("nan") > 0: issues.append("NaN positions %d" % num("nan"))
        if num("fell") > 0: issues.append("fell through the world %d" % num("fell"))
        if num("glErrors") > 0: warns.append("GL errors %d" % num("glErrors"))
        if num("inBuildings") > 2: warns.append("people in buildings %d" % num("inBuildings"))
        if num("onRoad") > 3: warns.append("walkers on the road %d" % num("onRoad"))
        ts = num("trafficSamples")
        if ts > 20 and num("stuckTraffic") / ts > 0.15: warns.append("stuck traffic %d/%d" % (num("stuckTraffic"), ts))
        if "mission_wheels" in name and num("storyStep") < 1: issues.append("mission Wheels did not complete")
        if "house_rules" in name and num("storyStep") < 2: issues.append("mission House Rules did not complete")
        if num("deaths") > 0 and "chase" not in name: warns.append("player went down %d" % num("deaths"))
    status = "FAIL" if issues else ("WARN" if warns else "PASS")
    rows.append((name, status, issues + warns, d))

with open(os.path.join(out, "summary.txt"), "w") as f:
    for name, status, notes, d in rows:
        line = "%-26s %-4s  peds %-5s veh %-5s sim %-6s ms  %s" % (name, status, d.get("avgPeds", "-"), d.get("avgVehicles", "-"), d.get("simMs", "-"), "; ".join(notes))
        print(line)
        f.write(line + "\n")
    p = sum(1 for r in rows if r[1] == "PASS"); w = sum(1 for r in rows if r[1] == "WARN"); x = sum(1 for r in rows if r[1] == "FAIL")
    line = "\n%d bots: %d pass, %d warn, %d fail" % (len(rows), p, w, x)
    print(line)
    f.write(line + "\n")

try:
    from PIL import Image, ImageDraw
    shots = []
    for name, status, notes, d in rows:
        ppm = os.path.join(out, name + ".ppm")
        if os.path.exists(ppm):
            im = Image.open(ppm).convert("RGB")
            im.save(os.path.join(out, name + ".png"))
            shots.append((name, status, im))
    if shots:
        tw, th, cols = 320, 180, 5
        rows_n = (len(shots) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * tw, rows_n * (th + 18)), (12, 12, 20))
        dr = ImageDraw.Draw(sheet)
        for i, (name, status, im) in enumerate(shots):
            x, y = (i % cols) * tw, (i // cols) * (th + 18)
            sheet.paste(im.resize((tw, th)), (x, y + 18))
            col = {"PASS": (110, 230, 140), "WARN": (255, 210, 90), "FAIL": (255, 90, 90)}[status]
            dr.text((x + 4, y + 3), "%s  %s" % (name, status), fill=col)
        sheet.save(os.path.join(out, "contact.png"))
except ImportError:
    pass
