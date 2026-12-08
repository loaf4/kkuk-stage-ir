#!/usr/bin/env python3
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
TESTS = Path("tests")


def command(*args, data=None, status=0, timeout=30):
    proc = subprocess.run(
        args, cwd=ROOT, input=data, text=True, capture_output=True, timeout=timeout
    )
    if proc.returncode != status:
        raise AssertionError(
            f"{' '.join(map(str, args))}: exit {proc.returncode}, expected {status}\n"
            f"{proc.stdout}{proc.stderr}"
        )
    return proc.stdout


def equal(actual, expected, description):
    if actual != expected:
        raise AssertionError(f"{description}: expected {expected!r}, got {actual!r}")


def i64(value):
    return {"i64": str(value)}


def observation(result, *events):
    return {"result": i64(result), "events": [
        {"label": label, "value": i64(value)} for label, value in events
    ]}


def blocks(module, name="main"):
    function = next(fn for fn in module["callables"] if fn["name"] == name)
    return {block["name"]: block for block in function["blocks"]}


def ops(block):
    return [instr["op"] for instr in block["instructions"]]


def check_ssa(module):
    graph = blocks(module)
    join = graph["join"]["instructions"]
    equal([instr["op"] for instr in join].count("phi"), 1, "phi at three-way merge")
    equal({edge["pred"] for edge in join[0]["incoming"]}, {"a", "b", "c"}, "merge inputs")
    loop_phis = [instr for instr in graph["head"]["instructions"] if instr["op"] == "phi"]
    equal(len(loop_phis), 2, "loop-carried values")
    for phi in loop_phis:
        equal({edge["pred"] for edge in phi["incoming"]}, {"join", "body"}, "loop phi inputs")


def check_sccp(module):
    graph = blocks(module)
    equal(set(graph), {"start", "head", "body", "done"}, "reachable blocks")
    equal(graph["start"]["terminator"], {"op": "jump", "target": "head"}, "constant entry branch")
    equal(graph["head"]["terminator"]["op"], "branch", "loop condition is no longer constant")
    equal(graph["body"]["terminator"], {"op": "jump", "target": "head"}, "pruned edge to live block")
    equal(ops(graph["done"]), ["add"], "phi with infeasible input eliminated")
    equal(graph["done"]["instructions"][0]["args"][1], i64(7), "value from feasible phi edge")


def check_dce(module):
    graph = blocks(module)
    equal(ops(graph["start"]), ["div"], "safe division and remainder removed")
    equal(graph["start"]["instructions"][0]["args"][1], {"var": "d"}, "possible error kept")
    equal(ops(graph["head"]), ["phi", "lt"], "dead loop phi removed")
    equal(ops(graph["body"]), ["add"], "only live loop update remains")
    equal(ops(graph["done"]), ["mul", "runtime", "call"], "effect roots and their dependencies")


def check_arithmetic(module):
    graph = blocks(module)
    equal(ops(graph["start"]), ["runtime"] * 4, "constant arithmetic folded")
    equal(ops(blocks(module, "zero")["start"]), ["rem"], "zero divisor kept")


def check_cse(module):
    graph = blocks(module)
    equal(ops(graph["start"]), ["add", "mul"], "dominating expressions")
    equal(ops(graph["left"]), ["sub"], "dominating and cascading duplicates removed")
    equal(ops(graph["right"]), ["sub"], "sibling expression kept")
    equal(ops(graph["join"]), ["phi", "sub", "add"], "expression after merge kept")


def check_lower(module):
    graph = blocks(module)
    equal(any("phi" in ops(block) for block in graph.values()), False, "phis lowered")
    latch = graph["latch"]["terminator"]
    equal(latch["op"], "branch", "latch branch kept")
    equal(latch["else"], "done", "exit skips edge copies")
    edge = graph[latch["then"]]
    equal(edge["terminator"], {"op": "jump", "target": "head"}, "split back edge")
    equal(set(ops(edge)), {"copy"}, "back-edge assignments")


def check_pipeline(module):
    graph = blocks(module)
    equal(set(graph), {"start", "work"}, "constant branch removed")
    equal(graph["start"]["terminator"], {"op": "jump", "target": "work"}, "constant branch simplified")
    equal(ops(graph["start"]), ["add"], "first computation retained")
    equal(ops(graph["work"]), ["add"], "both duplicate and dead computation removed")


ARITHMETIC_ZERO = (2, {"error": "arithmetic-zero", "events": []})
CASES = {
    "ssa": ("ssa", check_ssa, [
        ("main", [True, False, 2], observation(12)),
        ("main", [False, True, 1], observation(21)),
        ("main", [False, False, 0], observation(30)),
    ]),
    "sccp": ("sccp", check_sccp, [("main", [], observation(9))]),
    "dce": ("dce", check_dce, [
        ("main", [3, 2], observation(3, ("doubled", 6), ("called", 3))),
        ("main", [3, 0], ARITHMETIC_ZERO),
    ]),
    "arithmetic": ("sccp", check_arithmetic, [
        ("main", [], observation(-1, ("wrap", -(2**63)), ("min-div", -(2**63)),
                                 ("min-rem", 0), ("div", -2))),
        ("zero", [], ARITHMETIC_ZERO),
    ]),
    "cse": ("cse", check_cse, [
        ("main", [4, True], observation(12)),
        ("main", [4, False], observation(12)),
    ]),
    "lower-cfg": ("lower-cfg", check_lower, [
        ("main", [8, 3, 1, True], observation(-5)),
        ("main", [8, 3, 2, True], observation(5)),
        ("main", [8, 3, 1, False], observation(5)),
    ]),
    "pipeline-cfg": ("pipeline-cfg", check_pipeline, [
        ("main", [4], observation(10)),
        ("main", [2**63 - 1], observation(0)),
    ]),
}


def execute(path, entry, args, expected):
    status, expected_json = expected if isinstance(expected, tuple) else (0, expected)
    request = {"entry": entry, "args": [
        {"bool": arg} if isinstance(arg, bool) else i64(arg) for arg in args
    ]}
    actual = command("./stella", "ir-run", path, "--request", "-",
                     data=json.dumps(request), status=status)
    equal(json.loads(actual), expected_json, f"{path.name}, {entry}{args}")


def check_case(source, mode, check_output, runs, temp):
    # The fixtures use SIR for readability. Both optimizer input and output are JSON.
    input_path, output_path = temp / "input.json", temp / "output.json"
    command("./stella", "ir-convert", source, "--to", "json", "-o", input_path)
    original = input_path.read_text(encoding="utf-8")
    command("./stella", "ir-check", input_path)
    transformed = command("./stage2", mode, data=original)
    before, after = json.loads(original), json.loads(transformed)
    expected_form = "cfg" if mode in {"lower-cfg", "pipeline-cfg"} else "ssa"
    equal(after["form"], expected_form, "output form")
    for field in ("format", "version", "profile", "exports", "layouts", "frames"):
        equal(after[field], before[field], field)
    check_output(after)

    output_path.write_text(transformed, encoding="utf-8")
    command("./stella", "ir-check", output_path)
    for path in (input_path, output_path):
        for entry, args, expected in runs:
            execute(path, entry, args, expected)


def main():
    parser = argparse.ArgumentParser(description="Check stage2 passes with the Stella IR tools.")
    parser.add_argument("cases", nargs="*", metavar="CASE",
                        help=f"default: all. Cases: {', '.join(CASES)}, runtime")
    args = parser.parse_args()
    selected = args.cases or [*CASES, "runtime"]
    for name in selected:
        if name not in CASES and name != "runtime":
            parser.error(f"unknown case: {name}")

    command("./stella", "version")
    command("make", "-s", timeout=120)
    failed = []
    # The supplied Docker launcher mounts the repository at /work.
    with tempfile.TemporaryDirectory(prefix="stage2-tests-", dir=ROOT / "build") as directory:
        temp = Path(directory).relative_to(ROOT)
        for name in selected:
            try:
                if name == "runtime":
                    expected = json.loads((ROOT / "examples/runtime.expected.json").read_text())
                    check_case(Path("examples/runtime.sir"), "pipeline-cfg", lambda _: None,
                               [("main", [True, 10], expected)], temp)
                else:
                    mode, check_output, runs = CASES[name]
                    check_case(TESTS / f"{name}.sir", mode, check_output, runs, temp)
            except (AssertionError, KeyError, ValueError, StopIteration, subprocess.TimeoutExpired) as error:
                failed.append(name)
                print(f"FAIL {name}: {error}", file=sys.stderr, flush=True)
            else:
                print(f"OK   {name}", flush=True)

    print(f"{len(selected) - len(failed)}/{len(selected)} passed")
    return int(bool(failed))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError, subprocess.TimeoutExpired) as error:
        sys.exit(str(error))
