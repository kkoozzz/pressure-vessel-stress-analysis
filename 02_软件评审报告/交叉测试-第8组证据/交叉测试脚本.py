# -*- coding: utf-8 -*-
"""第 4 组对第 8 组梁桥分析软件的独立黑盒交叉测试脚本（只调用对方公开 CLI，不改动对方源码）。"""
import json, math, os, subprocess, sys, shutil
from pathlib import Path

REPO = Path(r"C:\Users\dell\Desktop\工程软件过程与质量课程设计\cross_test_group8_repo")
WORK = REPO / "out_cross"
SOLVE = REPO / "model_solver" / "solve.py"
POST = REPO / "post_export" / "post_export.py"
REQ_CLI = REPO / "ui_params" / "req_cli.py"
WORK.mkdir(exist_ok=True)

results = []
def check(name, ok, detail=""):
    results.append((name, bool(ok), detail))
    print(("PASS  " if ok else "FAIL  ") + name + ("  :: " + detail if detail else ""))

def run_solve(req, tag):
    safe = "".join(ch if ch.isalnum() or ch in "._-" else "_" for ch in tag)
    ip = WORK / f"{safe}_req.json"; op = WORK / f"{safe}_res.json"
    ip.write_text(json.dumps(req, ensure_ascii=False), encoding="utf-8")
    p = subprocess.run([sys.executable, "-X", "utf8", str(SOLVE), "--in", str(ip), "--out", str(op)],
                       cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
    res = json.loads(op.read_text(encoding="utf-8")) if op.exists() else None
    return p.returncode, res, p.stdout, p.stderr

def bridge(kind="simply_supported", L=20.0, b=0.3, h=0.8, E=3e10, nu=0.2):
    return {"type": kind, "L": L, "b": b, "h": h, "E": E, "nu": nu}

def req(bridge_d, cases, method="analytic", n_points=101, combinations=None):
    r = {"schema_version": "1.0", "project": "G4-cross-test", "bridge": bridge_d,
         "cases": cases, "solver": {"method": method, "n_points": n_points}}
    if combinations is not None: r["combinations"] = combinations
    return r

def close(a, b, rel=1e-5, abs_=1e-8):
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b)))

# 1. 简支梁偏置集中力 P=120 kN @ x=4 m（不在跨中，独立闭式解）
L, b, h, E, P, a = 20.0, 0.3, 0.8, 3e10, 120000.0, 4.0
I = b * h**3 / 12; W = b * h**2 / 6; EI = E * I
ra, rb = P * (L - a) / L, P * a / L
M_theory = P * a * (L - a) / L
w_at_load = P * a**2 * (L - a)**2 / (3 * EI * L)
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "name": "偏置集中力", "kind": "point", "P": P, "x": a}], n_points=21), "offcenter")
if res and res.get("results") and res["results"][0].get("ok"):
    r0 = res["results"][0]; ex = r0["extrema"]
    idx = min(range(len(r0["x"])), key=lambda i: abs(r0["x"][i] - a))
    check("T01 简支偏置集中力 弯矩极值", close(ex["M_max"], M_theory, 1e-4) and close(ex["M_max_x"], a, 1e-6),
          f"M_max={ex['M_max']} theory={M_theory}, x={ex['M_max_x']}")
    check("T02 简支偏置集中力 支反力/剪力", close(ex["V_max"], ra, 1e-4) and close(ex["V_min"], -rb, 1e-4),
          f"V_max={ex['V_max']} RA={ra}, V_min={ex['V_min']} -RB={-rb}")
    check("T03 简支偏置集中力 荷载点挠度", close(r0["w"][idx], w_at_load, 2e-3),
          f"w(x=4)={r0['w'][idx]} theory={w_at_load}")
    check("T04 简支偏置集中力 σ_max", close(ex["sigma_max"], M_theory / W, 1e-4),
          f"sigma={ex['sigma_max']} theory={M_theory/W}")
    check("T05 采样点数量与端点", len(r0["x"]) == 21 and close(r0["x"][0], 0) and close(r0["x"][-1], L))
else:
    check("T01-T05 简支偏置集中力求解", False, f"rc={rc} res={res}")

# 2. 悬臂梁全跨均布 q=8 kN/m，L=6 m
Lc, q, bc, hc, Ec = 6.0, 8000.0, 0.25, 0.5, 2.8e10
Ic = bc * hc**3 / 12; Wc = bc * hc**2 / 6; EIc = Ec * Ic
M_fixed = -q * Lc**2 / 2; w_free = q * Lc**4 / (8 * EIc)
rc, res, _, _ = run_solve(req(bridge("cantilever", Lc, bc, hc, Ec), [{"id": "LC1", "name": "均布", "kind": "uniform", "q": q}], n_points=61), "cant_uni")
if res and res.get("results") and res["results"][0].get("ok"):
    r0 = res["results"][0]; ex = r0["extrema"]
    check("T06 悬臂均布 固端弯矩", close(ex["M_min"], M_fixed, 1e-4) and close(ex["M_min_x"], 0.0, 1e-6),
          f"M_min={ex['M_min']} theory={M_fixed}")
    check("T07 悬臂均布 自由端挠度", close(ex["w_max"], w_free, 3e-3) and close(ex["w_max_x"], Lc, 1e-6),
          f"w_max={ex['w_max']} theory={w_free}")
    check("T08 悬臂均布 固端剪力/应力", close(ex["V_max"], q * Lc, 1e-4) and close(ex["sigma_max"], abs(M_fixed) / Wc, 1e-4),
          f"V_max={ex['V_max']}, sigma={ex['sigma_max']} vs {abs(M_fixed)/Wc}")
else:
    check("T06-T08 悬臂均布求解", False, f"rc={rc} res={res}")

# 3. 悬臂梁集中力 P=50 kN @ 距固端 3 m，L=6 m（偏置，非自由端）
P2, a2 = 50000.0, 3.0
w_tip_theory = P2 * a2**2 * (3 * Lc - a2) / (6 * EIc)
rc, res, _, _ = run_solve(req(bridge("cantilever", Lc, bc, hc, Ec), [{"id": "LC1", "name": "偏置集中力", "kind": "point", "P": P2, "x": a2}], n_points=61), "cant_pt")
if res and res.get("results") and res["results"][0].get("ok"):
    r0 = res["results"][0]; ex = r0["extrema"]
    check("T09 悬臂偏置集中力 固端弯矩", close(ex["M_min"], -P2 * a2, 1e-4) and close(ex["M_min_x"], 0.0, 1e-6),
          f"M_min={ex['M_min']} theory={-P2*a2}")
    check("T10 悬臂偏置集中力 自由端挠度", close(r0["w"][-1], w_tip_theory, 3e-3) and ex["w_max_x"] > a2,
          f"w_tip={r0['w'][-1]} theory={w_tip_theory}, w_max_x={ex['w_max_x']}")
else:
    check("T09-T10 悬臂偏置集中力求解", False, f"rc={rc} res={res}")

# 4. 多工况线性叠加（含负系数）：COMB = LC1 - 0.5*LC2
base_cases = [{"id": "LC1", "name": "均布", "kind": "uniform", "q": 10000.0},
              {"id": "LC2", "name": "跨中集中", "kind": "point", "P": 100000.0, "x": 10.0}]
comb = [{"id": "COMB1", "name": "基本组合-折减", "terms": [{"case": "LC1", "factor": 1.0}, {"case": "LC2", "factor": -0.5}]}]
rc, res, _, _ = run_solve(req(bridge(), base_cases, n_points=11, combinations=comb), "combo")
if res and len(res.get("results", [])) == 3 and all(x.get("ok") for x in res["results"]):
    r1, r2, r3 = res["results"]
    ok_arr = all(close(a3, a1 - 0.5 * a2, 1e-6) for k in ("M", "V", "w", "sigma") for a1, a2, a3 in zip(r1[k], r2[k], r3[k]))
    check("T11 组合=1.0*LC1-0.5*LC2 数组逐点线性叠加", ok_arr)
    check("T12 组合 meta 标记", r3.get("meta", {}).get("combined") is True and r3.get("meta", {}).get("solver") == "superposition-v1",
          f"meta={r3.get('meta')}")
    # 独立求导：x<10m 段 V=100000-10000x - 0.5*50000 = 0 => x=7.5m，M=q x(L-x)/2 - 0.5*(P/2*x)
    xm = 7.5; M_comb_theory = 10000 * xm * (20 - xm) / 2 - 0.5 * (100000 / 2 * xm)
    check("T13 组合极值", close(r3["extrema"]["M_max"], M_comb_theory, 1e-5) and close(r3["extrema"]["M_max_x"], xm, 1e-6),
          f"M_max={r3['extrema']['M_max']} @x={r3['extrema'].get('M_max_x')} expected={M_comb_theory} @x={xm}")
else:
    check("T11-T13 组合求解", False, f"rc={rc}")

# 5. 边界与异常输入
def expect_error(tag, r, code=None, rc_expected=2):
    rc, res, _, _ = run_solve(r, tag)
    codes = []
    if res:
        if res.get("error"): codes.append(res["error"].get("code"))
        for item in res.get("results", []):
            if item.get("error"): codes.append(item["error"].get("code"))
    ok = (rc == rc_expected) and (res is not None) and (res.get("ok") is False or any(x.get("ok") is False for x in res.get("results", [])))
    if code: ok = ok and code in codes
    check("E-" + tag, ok, f"rc={rc} codes={codes} expected={code}")
    return res

expect_error("q=0", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 0}]), "E_INVALID_VALUE")
expect_error("P<0", req(bridge(), [{"id": "LC1", "kind": "point", "P": -1, "x": 10}]), "E_INVALID_VALUE")
expect_error("x<0", req(bridge(), [{"id": "LC1", "kind": "point", "P": 1000, "x": -0.1}]), "E_INVALID_LOAD_X")
expect_error("x>L", req(bridge(), [{"id": "LC1", "kind": "point", "P": 1000, "x": 20.1}]), "E_INVALID_LOAD_X")
expect_error("L=0", req(bridge(L=0), [{"id": "LC1", "kind": "uniform", "q": 100}]), "E_INVALID_VALUE")
expect_error("continuous", req(bridge("continuous"), [{"id": "LC1", "kind": "uniform", "q": 100}]), "E_UNSUPPORTED_TYPE")
expect_error("n_points=4", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}], n_points=4), "E_INVALID_VALUE")
expect_error("n_points=10002", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}], n_points=10002), "E_INVALID_VALUE")
expect_error("重复case_id", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}, {"id": "LC1", "kind": "uniform", "q": 200}]), "E_INVALID_VALUE")
expect_error("组合引用不存在工况", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}], combinations=[{"id": "C1", "terms": [{"case": "LC9", "factor": 1}]}]), "E_INVALID_VALUE")
expect_error("组合terms为空", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}], combinations=[{"id": "C1", "terms": []}]), "E_MISSING_FIELD")
expect_error("组合id与工况重复", req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 100}], combinations=[{"id": "LC1", "terms": [{"case": "LC1", "factor": 1}]}]), "E_INVALID_VALUE")
expect_error("nu=0.5", req(bridge(nu=0.5), [{"id": "LC1", "kind": "uniform", "q": 100}]), "E_INVALID_VALUE")
expect_error("缺bridge", {"schema_version": "1.0", "cases": [{"id": "LC1", "kind": "uniform", "q": 100}]}, "E_MISSING_FIELD")

# 6. 单工况失败、其余工况继续
mix = req(bridge(), [{"id": "OK", "kind": "uniform", "q": 1000}, {"id": "BAD", "kind": "point", "P": 1000, "x": 99.0}])
rc, res, _, _ = run_solve(mix, "mixed")
ok_mix = bool(res and rc == 2 and len(res.get("results", [])) == 2 and res["results"][0].get("ok") is True and res["results"][1].get("ok") is False and res["results"][1].get("error", {}).get("code") == "E_INVALID_LOAD_X")
check("T14 单工况失败其余继续", ok_mix, f"rc={rc}, results={[(x.get('case_id'), x.get('ok'), x.get('error')) for x in (res or {}).get('results', [])]}")

# 7. 集中力作用在支座端点（边界值合法，应可求解）
for tag, xv in (("x=0", 0.0), ("x=L", 20.0)):
    rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "point", "P": 10000, "x": xv}], n_points=5), f"edge_{tag.replace('=','')}")
    okbool = bool(res and rc == 0 and res.get("ok") and res["results"][0].get("ok"))
    detail = f"rc={rc}"
    if okbool:
        ex = res["results"][0]["extrema"]
        detail += f" M_max={ex.get('M_max')} w_max={ex.get('w_max')} sigma_max={ex.get('sigma_max')}"
        okbool = close(ex.get("M_max", 1), 0.0, 1e-8, 1e-6) and close(ex.get("w_max", 1), 0.0, 1e-8, 1e-9)
    check(f"T15 端点集中力 {tag}", okbool, detail)

# 8. beam_fem 与解析解、收敛性
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "point", "P": 100000.0, "x": 10.0}], method="beam_fem", n_points=101), "fem_mid")
if res and res.get("results") and res["results"][0].get("ok"):
    r0 = res["results"][0]; meta = r0.get("meta", {})
    check("T16 beam_fem 跨中挠度与解析解一致", abs(meta.get("error", {}).get("rel_err_w_max", 1)) < 1e-2,
          f"rel_err_w_max={meta.get('error', {}).get('rel_err_w_max')}")
else:
    check("T16 beam_fem 求解", False, f"rc={rc} res={res}")

# 9. n_points 边界 5 与 10001 合法
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 1000}], n_points=5), "np5")
check("T17 n_points=5 合法", rc == 0 and res and res.get("ok") and len(res["results"][0]["x"]) == 5)
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 1000}], n_points=10001), "np10001")
check("T18 n_points=10001 合法", rc == 0 and res and res.get("ok") and len(res["results"][0]["x"]) == 10001)

# 10. 后处理导出
outdir = WORK / "post_combo"
p = subprocess.run([sys.executable, "-X", "utf8", str(POST), "--res", str(WORK / "combo_res.json"), "--outdir", str(outdir)],
                   cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
files = sorted(x.name for x in outdir.glob("*")) if outdir.exists() else []
check("T19 后处理 CSV/SVG/摘要输出", p.returncode == 0 and all(any(f.startswith(cid) for f in files) for cid in ("LC1", "LC2", "COMB1")) and len(files) >= 15,
      f"rc={p.returncode}, files={len(files)}, sample={files[:8]}")
csvp = outdir / "COMB1.csv"
if csvp.exists():
    lines = csvp.read_text(encoding="utf-8-sig").splitlines()
    check("T20 组合 CSV 行数与表头", len(lines) == 12 and all(k in lines[0] for k in ("x", "M", "V", "w", "sigma")),
          f"lines={len(lines)}, header={lines[0] if lines else ''}")
# --case 只导出一个工况
outdir2 = WORK / "post_one"
p = subprocess.run([sys.executable, "-X", "utf8", str(POST), "--res", str(WORK / "combo_res.json"), "--outdir", str(outdir2), "--case", "COMB1"],
                   cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
files2 = sorted(x.name for x in outdir2.glob("*")) if outdir2.exists() else []
check("T21 后处理 --case 过滤", p.returncode == 0 and files2 and all(f.startswith("COMB1") for f in files2),
      f"rc={p.returncode}, files={files2}")

# 11. req_cli --preset 与 --check
p = subprocess.run([sys.executable, "-X", "utf8", str(REQ_CLI), "--list-presets"], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
check("T22 req_cli 列出预设", p.returncode == 0 and "simple_uniform" in p.stdout, f"rc={p.returncode}")
preq = WORK / "cli_req.json"
p = subprocess.run([sys.executable, "-X", "utf8", str(REQ_CLI), "--preset", "cantilever_uniform", "--out", str(preq)], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
if p.returncode == 0 and preq.exists():
    rc2, res2, _, _ = run_solve(json.loads(preq.read_text(encoding="utf-8")), "cli_preset")
    check("T23 req_cli 生成悬臂均布预设可求解", rc2 == 0 and res2 and res2.get("ok"), f"rc={rc2}")
else:
    check("T23 req_cli 生成悬臂均布预设可求解", False, f"rc={p.returncode} {p.stderr}")
p = subprocess.run([sys.executable, "-X", "utf8", str(REQ_CLI), "--check", str(REPO / "fixtures" / "req_simple_uniform.json")], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
check("T24 req_cli --check 合法样例", p.returncode == 0)

# 12. VTK 导出可选
vtu = WORK / "svt.vtu"
outv = WORK / "vtk_res.json"
p = subprocess.run([sys.executable, "-X", "utf8", str(SOLVE), "--in", str(REPO / "fixtures" / "req_simple_uniform.json"), "--out", str(outv), "--vtk", str(vtu)],
                   cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
check("T25 --vtk 输出 VTK 文件", p.returncode == 0 and vtu.exists() and vtu.stat().st_size > 0, f"rc={p.returncode}, exists={vtu.exists()}")

# 13. 非采样网格上的极值定位（集中力 x=7.5m，n_points=5 网格 0/5/10/15/20 不含 7.5）
P3, a3, L3 = 80000.0, 7.5, 20.0
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "point", "P": P3, "x": a3}], n_points=5), "nongrid")
if res and res.get("results") and res["results"][0].get("ok"):
    r0 = res["results"][0]; ex = r0["extrema"]
    xw_theory = L3 - math.sqrt((L3**2 - a3**2) / 3)
    plot_x = [p["x"] for p in r0.get("meta", {}).get("plot_points", [])]
    check("T26 非网格点 M_max_x 精确定位", close(ex["M_max"], P3 * a3 * (L3 - a3) / L3, 1e-4) and close(ex["M_max_x"], a3, 1e-6),
          f"M_max={ex['M_max']} @ {ex['M_max_x']}")
    check("T27 非网格点 w_max_x 精确定位", close(ex["w_max_x"], xw_theory, 2e-3), f"w_max_x={ex['w_max_x']} theory={xw_theory}")
    check("T28 plot_points 含荷载尖角两侧", plot_x.count(a3) >= 2, f"plot_x={plot_x}")
else:
    check("T26-T28 非网格点极值", False, f"rc={rc}")

# 14. 组合依赖工况失败
badcombo = [{"id": "COMB1", "terms": [{"case": "BAD", "factor": 1.0}, {"case": "GOOD", "factor": 1.0}]}]
rc, res, _, _ = run_solve(req(bridge(), [{"id": "BAD", "kind": "point", "P": 1000, "x": 99.0}, {"id": "GOOD", "kind": "uniform", "q": 1000}], combinations=badcombo), "badcombo")
byid = {r["case_id"]: r for r in (res or {}).get("results", [])}
ok_bc = rc == 2 and byid.get("GOOD", {}).get("ok") is True and byid.get("COMB1", {}).get("ok") is False and byid.get("COMB1", {}).get("error", {}).get("code") == "E_COMBINATION_BASE_FAILED"
check("T29 组合依赖失败返回 E_COMBINATION_BASE_FAILED", ok_bc, f"rc={rc} ids={[(k, v.get('ok'), v.get('error')) for k, v in byid.items()]}")

# 15. beam_fem 组合元数据
rc, res, _, _ = run_solve(req(bridge(), [{"id": "LC1", "kind": "uniform", "q": 10000}, {"id": "LC2", "kind": "point", "P": 100000, "x": 10}], method="beam_fem", n_points=11,
                               combinations=[{"id": "COMB1", "terms": [{"case": "LC1", "factor": 1}, {"case": "LC2", "factor": 1}]}]), "femcombo")
if res and res.get("ok"):
    meta = res["results"][-1].get("meta", {})
    check("T30 beam_fem 组合元数据", meta.get("base_solver") == "beam-fem-eb2-v1" and meta.get("combined") is True and "error" in meta,
          f"meta keys={list(meta.keys())}, base_solver={meta.get('base_solver')}")
else:
    check("T30 beam_fem 组合元数据", False, f"rc={rc}")

# 16. 畸形 JSON 与顶层非对象
for tag, raw in (("malformed", "{bad json"), ("toplevel_array", "[1,2,3]")):
    ip = WORK / f"raw_{tag}_req.json"; op = WORK / f"raw_{tag}_res.json"
    ip.write_text(raw, encoding="utf-8")
    if op.exists(): op.unlink()
    p = subprocess.run([sys.executable, "-X", "utf8", str(SOLVE), "--in", str(ip), "--out", str(op)], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
    rr = json.loads(op.read_text(encoding="utf-8")) if op.exists() else None
    okr = p.returncode == 2 and rr and rr.get("ok") is False and rr.get("error", {}).get("code") == "E_INVALID_JSON"
    check(f"T31 畸形输入 {tag}", okr, f"rc={p.returncode} code={(rr or {}).get('error', {}).get('code')}")

# 17. 单工况失败时后处理只导出成功工况
outmix = WORK / "post_mixed"
if outmix.exists(): shutil.rmtree(outmix)
p = subprocess.run([sys.executable, "-X", "utf8", str(POST), "--res", str(WORK / "mixed_res.json"), "--outdir", str(outmix)], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
filesm = sorted(x.name for x in outmix.glob("*")) if outmix.exists() else []
check("T32 后处理单工况失败仅导成功工况", p.returncode == 2 and len(filesm) == 6 and all(f.startswith("OK") for f in filesm), f"rc={p.returncode} files={filesm}")

# 18. 后处理 --no-plot --no-csv
outnp = WORK / "post_noplot"
if outnp.exists(): shutil.rmtree(outnp)
p = subprocess.run([sys.executable, "-X", "utf8", str(POST), "--res", str(WORK / "combo_res.json"), "--outdir", str(outnp), "--no-plot", "--no-csv", "--case", "LC1"], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
fnp = sorted(x.name for x in outnp.glob("*")) if outnp.exists() else []
check("T33 后处理 --no-plot --no-csv", p.returncode == 0 and fnp == ["LC1_summary.txt"], f"rc={p.returncode} files={fnp}")

# 19. 输出目录不存在时退出码 3
p = subprocess.run([sys.executable, "-X", "utf8", str(SOLVE), "--in", str(REPO / "fixtures" / "req_simple_uniform.json"), "--out", str(WORK / "no_such_dir_xyz" / "res.json")],
                   cwd=str(REPO), capture_output=True, text=True, encoding="utf-8", errors="replace")
check("T34 输出目录不存在退出码 3", p.returncode == 3 and "无法写出结果文件" in (p.stdout + p.stderr), f"rc={p.returncode}")

passed = sum(1 for _, ok, _ in results if ok)
print(f"\nSUMMARY {passed}/{len(results)} passed")
for name, ok, detail in results:
    if not ok:
        print("FAILED:", name, detail)