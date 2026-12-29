"""End-to-end native engine checks; all subprocesses and files stay in the workspace."""
from __future__ import annotations
import json
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
EXE = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/release/src/engine/CubeExplorerEngine.exe"
WORK = ROOT / "cache/engine-integration"
WORK.mkdir(parents=True, exist_ok=True)
VERSION = re.search(r"project\(\w+ VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")).group(1)
checks = 0

def require(condition, message):
    global checks
    checks += 1
    if not condition:
        raise AssertionError(message)

class Client:
    def __init__(self):
        self.next_id = 0
        self.queue = queue.Queue()
        self.err = (ROOT / "logs/engine-integration-stderr.txt").open("w", encoding="utf-8")
        self.process = subprocess.Popen(
            [str(EXE), "--workspace", str(WORK), "--tables", str(EXE.parent / "tables/original" if (EXE.parent / "tables/original").exists() else ROOT / "tables/original")],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err, text=True, encoding="utf-8",
            cwd=ROOT, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        try:
            for line in self.process.stdout:
                self.queue.put(json.loads(line))
        except Exception as error:
            self.queue.put(error)
        finally:
            self.queue.put(RuntimeError("engine stdout closed"))

    def call(self, op, expect_error=False, **arguments):
        self.next_id += 1
        request = {"id": self.next_id, "op": op, **arguments}
        self.process.stdin.write(json.dumps(request, ensure_ascii=False) + "\n")
        self.process.stdin.flush()
        response = self.queue.get(timeout=30)
        if isinstance(response, Exception):
            raise response
        require(response["id"] == self.next_id, "response correlation failed")
        require(response["ok"] != expect_error, f"unexpected response: {response}")
        return response.get("error") if expect_error else response["result"]

    def wait(self, job_id, seconds=30):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            status = self.call("status", job_id=job_id)
            if status["done"]:
                return status
            time.sleep(0.02)
        raise AssertionError(f"job did not finish: {status}")

    def close(self):
        try:
            if self.process.poll() is None:
                self.call("shutdown")
                self.process.wait(timeout=10)
        finally:
            if self.process.poll() is None:
                self.process.kill()
            self.err.close()

# Job files from earlier engine sessions are unreachable records; the engine
# removes those older than the retention period at startup and keeps fresh ones.
JOBS = WORK / "jobs"
JOBS.mkdir(parents=True, exist_ok=True)
stale_probe = JOBS / "00000000-0000-4000-8000-000000000001.jsonl"
fresh_probe = JOBS / "00000000-0000-4000-8000-000000000002.json"
fresh_partner = fresh_probe.with_suffix(".jsonl")  # old itself, but its job is not
foreign_probe = JOBS / "retention-probe-notes.json"
for probe in (stale_probe, fresh_probe, fresh_partner, foreign_probe):
    probe.write_text("{}\n", encoding="utf-8")
old_time = time.time() - 30 * 86400
for probe in (stale_probe, fresh_partner, foreign_probe):
    os.utime(probe, (old_time, old_time))

client = Client()
try:
    capabilities = client.call("capabilities")
    require(capabilities["job_retention_days"] == 7 and capabilities["pruned_job_files"] >= 1,
            f"job retention not reported: {capabilities.get('job_retention_days')}, {capabilities.get('pruned_job_files')}")
    require(not stale_probe.exists() and fresh_probe.exists() and fresh_partner.exists(), "startup pruning must remove only old jobs")
    require(foreign_probe.exists(), "startup pruning removed a file that is not a job")
    for probe in (fresh_probe, fresh_partner, foreign_probe):
        probe.unlink()
    require(capabilities["version"] == VERSION, "engine release version mismatch")
    require(capabilities["formula_rotation_cost"] == 0, "wrong rotation cost")
    require(set(capabilities["modes"]) == {"two_phase", "optimal", "formula", "template"}, "mode capability mismatch")
    require(capabilities["formula_defaults"] == {"min_turns": 0, "max_turns": -1, "max_results": 0, "time_limit_ms": 0, "node_limit": 0},
            "formula defaults must not impose hidden limits")
    require(capabilities["formula_unlimited_depth"] == -1 and capabilities["formula_max_turns"] > 40, "formula depth capability retained old limit")
    client.call("validate", request={"mode": "two_phase", "scramble": "R U"})
    client.call("validate", expect_error=True, request={"mode": "two_phase", "scramble": "R", "modulo_u": True})
    client.call("validate", expect_error=True, request={"mode": "formula", "scramble": "R", "time_limit_ms": -1})
    client.call("validate", expect_error=True, request={"mode": "formula", "scramble": "", "typo_parameter": True})
    applied = client.call("apply", request={"scramble": ""}, moves="r U x")
    require(applied["turns"] == 2 and applied["rotations"] == 1, "apply counters wrong")
    checked = client.call("validate", request={"mode": "formula", "pattern": applied["pattern"]})
    require(checked["facelets"] == applied["facelets"], "structured pattern round trip failed")
    client.call("validate", expect_error=True, request={"mode": "formula", "pattern": {**applied["pattern"], "center_orii": [0] * 6}})
    client.call("validate", expect_error=True, request={"mode": "two_phase", "scramble": "", "quotient_free_rotations": False})
    client.call("validate", expect_error=True, request={"mode": "two_phase", "scramble": "", "initial_solution": ""})
    client.call("validate", expect_error=True, request={"mode": "optimal", "scramble": "R", "modulo_u": True})
    client.call("validate", expect_error=True, request={"mode": "optimal", "scramble": "R", "target_turns": 20})
    client.call("validate", expect_error=True, request={"mode": "optimal", "scramble": "R", "initial_solution": "R"})
    client.call("validate", expect_error=True, request={"mode": "optimal", "scramble": "R", "excluded_solutions": ["r'"]})
    client.call("validate", request={"mode": "formula", "scramble": "R", "min_turns": 41, "max_turns": -1})
    client.call("validate", request={"mode": "formula", "scramble": "R", "max_turns": 256})
    client.call("validate", expect_error=True, request={"mode": "formula", "scramble": "R", "max_turns": -2})
    client.call("validate", expect_error=True, request={"mode": "formula", "scramble": "R", "use_triple_search": True})
    client.call("validate", expect_error=True, request={"mode": "optimal", "scramble": "R", "use_triple_search": True})

    conflicting = {"cp": [-1]*8, "co": [3]*4 + [6]*4, "ep": [-1]*12, "eo": [-1]*12}
    client.call("validate", expect_error=True, request={"mode": "formula", "pattern": conflicting})
    deep = {"mode": "formula", "scramble": "D", "allowed_moves": ["R", "U"], "modulo_u": False,
            "heuristic": "none", "memoize_dead_ends": False, "min_turns": 2147483647, "max_turns": 2147483647}
    guard = client.call("submit", items=[deep, {**deep, "node_limit": 50000}])["job_id"]
    protected, capped = client.wait(guard)["items"]
    require(protected["stop_reason"] == "resource_limit" and not protected["summary"]["search_complete"],
            "Deep search must report its resource stop, never claim exhaustion")
    require(capped["stop_reason"] == "node_limit" and capped["summary"]["nodes"] == 50000,
            "Node budget must still work for very deep requests")

    if os.name == "nt":
        import ctypes

        def handles():
            count = ctypes.c_ulong()
            handle = ctypes.c_void_p(int(client.process._handle))
            require(ctypes.windll.kernel32.GetProcessHandleCount(handle, ctypes.byref(count)), "Read handle count")
            return count.value

        # Completed and all-invalid jobs must not keep a writer per job.
        before = handles()
        for n in range(24):
            spec = {"mode": "formula", "scramble": "", "max_turns": 0, "memoize_dead_ends": False}
            finished = client.call("submit", items=[spec if n % 2 else {"mode": "unknown"}])["job_id"]
            require(not client.wait(finished)["persistence_error"], "Unexpected snapshot error")
        require(handles() <= before + 6, "Result handles accumulated across completed jobs")
        require(client.call("results", job_id=finished)["available"] == 1, "Cannot page a closed result file")

        # Holding the old file without delete sharing prevents an atomic replace.
        running = client.call("submit", items=[{**deep, "allowed_moves": ["R","U","F"],
                                                "min_turns": 1, "max_turns": -1}])["job_id"]
        snapshot = JOBS / (running + ".json")
        original = snapshot.read_bytes()
        with snapshot.open("rb"):
            client.call("cancel", job_id=running)
            failed_save = client.wait(running)
            require(failed_save["persistence_error"] and snapshot.read_bytes() == original,
                    "Failed snapshot replacement hid the error or destroyed the previous state")
        # The engine retries by itself once the file is free again.
        deadline = time.monotonic() + 10
        while client.call("status", job_id=running)["persistence_error"]:
            require(time.monotonic() < deadline, "Snapshot retry did not recover")
            time.sleep(0.05)
        require(json.loads(snapshot.read_text(encoding="utf-8"))["done"], "Recovered snapshot is incomplete")

    # A stray control byte is a bad request, not the end of the session.
    client.process.stdin.write("\x1a\n")
    client.process.stdin.flush()
    stray = client.queue.get(timeout=30)
    require(isinstance(stray, dict) and not stray["ok"], "Ctrl-Z byte ended the session")
    # Unnamed items never collide with a caller's own ids.
    quick = {"mode": "formula", "scramble": "", "max_turns": 0}
    ids = client.call("submit", items=[{**quick, "id": "1"}, quick, {**quick, "id": "item-1"}])["item_ids"]
    require(ids == ["1", "item-item-1", "item-1"], f"Default item ids collide: {ids}")
    client.call("submit", expect_error=True, items=[{**quick, "id": "1"}, {**quick, "id": "1"}])
    # An empty item_id must not cancel the whole batch.
    open_ended = {**deep, "allowed_moves": ["R", "U", "F"], "min_turns": 1, "max_turns": -1}
    keep = client.call("submit", items=[{**quick, "id": "a"}, {**quick, "id": "b"}, {**open_ended, "id": "c"}], parallelism=1)["job_id"]
    client.call("cancel", expect_error=True, job_id=keep, item_id="")
    deadline = time.monotonic() + 10
    while [i["state"] for i in client.call("status", job_id=keep)["items"]] != ["completed", "completed", "running"]:
        require(time.monotonic() < deadline, "Items did not reach the expected states")
        time.sleep(0.02)
    # The saved state catches up although the last item keeps running.
    while [i["state"] for i in json.loads((JOBS / (keep + ".json")).read_text(encoding="utf-8"))["items"]][:2] != ["completed"] * 2:
        require(time.monotonic() < deadline, "Delayed snapshot was never written")
        time.sleep(0.05)
    client.call("cancel", job_id=keep)
    client.wait(keep)

    # Three rows of about 3 MiB each: pages must stay below a client's line limit.
    one_corner = {"cp": [-1]*8, "co": [1] + [-1]*7, "ep": [-1]*12, "eo": [-1]*12}
    big = client.call("submit", items=[{"id": "x" * (3 << 20), "mode": "formula", "pattern": one_corner,
                                        "move_symbols": "RUF", "max_turns": 5, "max_results": 3}])["job_id"]
    total = client.wait(big)["result_count"]
    require(total == 3, "Expected three oversized rows")
    cursor, pages = 0, 0
    while True:
        page = client.call("results", job_id=big, cursor=cursor)
        require(len(page["results"]) == page["next_cursor"] - cursor >= 1, "Short page lost its cursor")
        require([row["sequence"] for row in page["results"]] == list(range(cursor, page["next_cursor"])), "Page order")
        cursor, pages = page["next_cursor"], pages + 1
        if not page["has_more"]:
            break
    require(cursor == total and pages == 3, "Oversized rows must be split over pages without loss")

    batch = [
        {"id": "ordinary-u", "mode": "two_phase", "scramble": "U"},
        {"id": "formula-u", "mode": "formula", "scramble": "U", "max_turns": 2},
        {"id": "wide", "mode": "formula", "scramble": "r U", "move_symbols": "URr", "max_turns": 3, "max_results": 20},
        {"id": "generator", "mode": "formula", "direction": "generate", "scramble": "U R", "move_symbols": "UR", "max_turns": 2},
        {"id": "exact-generator", "mode": "two_phase", "direction": "generate", "scramble": "R U F2"},
        {"id": "invalid", "mode": "two_phase", "scramble": "R rubbish"},
        {"id": "invalid-centers", "mode": "two_phase", "scramble": "R", "center_ori": [0] * 6},
        {"id": "node-limit", "mode": "formula", "scramble": "R F U L", "max_turns": 10, "node_limit": 1, "heuristic": "none"},
        {"id": "optimal", "mode": "optimal", "scramble": "R U F2", "max_turns": 3},
        {"id": "optimal-generator", "mode": "optimal", "direction": "generate", "scramble": "R U R' U'", "max_turns": 4},
        {"id": "optimal-candidate", "mode": "optimal", "scramble": "R U", "initial_solution": "U' R' F F'", "node_limit": 1},
        {"id": "optimal-gen-candidate", "mode": "optimal", "direction": "generate", "scramble": "R U", "initial_solution": "F F' R U", "node_limit": 1},
        {"id": "triple", "mode": "two_phase", "scramble": "R U F2 L D B'", "use_triple_search": True},
        {"id": "triple-generator", "mode": "two_phase", "direction": "generate", "scramble": "R U F2", "use_triple_search": True},
        {"id": "triple-node-limit", "mode": "two_phase", "scramble": "R U F2 L D B'", "use_triple_search": True, "node_limit": 1},
    ]
    submitted = client.call("submit", items=batch, parallelism=3)
    job = submitted["job_id"]
    status = client.wait(job)
    states = {item["item_id"]: item for item in status["items"]}
    require(states["invalid"]["state"] == "invalid", "invalid batch item accepted")
    require(states["invalid-centers"]["state"] == "invalid", "center constraints silently ignored")
    require(states["node-limit"]["stop_reason"] == "node_limit", "node limit misreported")
    rows = []
    cursor = 0
    while True:
        page = client.call("results", job_id=job, cursor=cursor, limit=2)
        rows.extend(page["results"])
        require(page["next_cursor"] == cursor + len(page["results"]), "unstable pagination")
        cursor = page["next_cursor"]
        if not page["has_more"]:
            break
    require([r["sequence"] for r in rows] == list(range(len(rows))), "pagination duplicated or skipped a row")
    require(len(rows) == status["result_count"], "result count disagrees with pagination")
    by_item = {}
    for row in rows:
        solution = row["solution"]
        by_item.setdefault(row["item_id"], []).append(solution)
        require(solution["verified"], "unverified formula published")
        require(solution["turns"] + solution["rotations"] == len(solution["actions"]), "structured counter mismatch")
        require(len(solution["moves"]) == len(solution["actions"]), "action/token mismatch")
        for action in solution["actions"]:
            require(action["turn_cost"] == (0 if action["symbol"] in "xyz" else 1), "wrong per-action cost")
    require(by_item["ordinary-u"][0]["turns"] == 1, "ordinary U became zero")
    require(by_item["formula-u"][0]["turns"] == 0, "formula U is not zero")
    require(all(s["turns"] == 2 for s in by_item["generator"]), "generation target direction is wrong")
    require(bool(by_item["wide"]), "wide request returned no results")
    require(states["triple"]["summary"]["search_axes"] == states["triple-generator"]["summary"]["search_axes"] == 3,
            "two-phase triple flag did not select three actual search axes")
    require(states["triple-node-limit"]["stop_reason"] == "node_limit" and states["triple-node-limit"]["summary"]["nodes"] == 1,
            "three-axis API multiplied the shared node budget")
    for result in by_item["triple"] + by_item["triple-generator"]:
        require(0 <= result["search_axis"] < 3, "winning axis diagnostic missing")
    generated = client.call("apply", request={"scramble": ""}, moves=by_item["triple-generator"][-1]["formula"])
    generated_target = client.call("validate", request={"mode": "two_phase", "scramble": "R U F2"})
    require(generated["facelets"] == generated_target["facelets"], "triple generator did not produce exact target")
    require(by_item["optimal"][0]["optimality_proven"] and by_item["optimal"][0]["turns"] == 3, "true optimal proof missing")
    require(by_item["optimal-generator"][0]["optimality_proven"] and by_item["optimal-generator"][0]["turns"] == 4, "optimal generator failed")
    for name in ("optimal-candidate", "optimal-gen-candidate"):
        require(not by_item[name][0]["optimality_proven"] and by_item[name][0]["turns"] == 4, "budget candidate falsely marked optimal")
        require(states[name]["stop_reason"] == "node_limit" and not states[name]["summary"]["optimality_proven"], "candidate stop/proof summary mismatch")
    # What a result claims about its final cube must be a valid input again.
    ends = [{"id": f"{mode}-{direction}-{word}", "mode": mode, "direction": direction, "scramble": word}
            for mode in ("two_phase", "optimal") for direction in ("solve", "generate")
            for word in [face + power for face in "URFDLB" for power in ("", "2", "'")] + ["x R", "x2 R U"]]
    ends_job = client.call("submit", items=ends, parallelism=4)["job_id"]
    client.wait(ends_job)
    for row in client.call("results", job_id=ends_job, limit=len(ends))["results"]:
        final = row["solution"]["terminal"]
        known = "-generate-" in row["item_id"]
        require(all((value >= 0) == known for value in final["center_ori"]), f"{row['item_id']}: wrong center knowledge")
        again = client.call("validate", request={"mode": "formula", "pattern": final})
        require(again["facelets"] == row["solution"]["terminal_facelets"], f"{row['item_id']}: final cube changed")
    persisted = [json.loads(line) for line in Path(page["result_file"]).read_text(encoding="utf-8").splitlines()]
    require(persisted == rows, "persisted results disagree with returned rows")
    client.call("results", expect_error=True, job_id=job, cursor=len(rows) + 1)
    client.call("cancel", job_id=job)
    require(client.call("status", job_id=job)["done"], "cancelling finished job changed completion")
    previous = by_item["optimal-generator"][0]["formula"]
    next_job = client.call("submit", items=[{"mode": "optimal", "direction": "generate", "scramble": "R U R' U'",
                                           "max_turns": 10, "excluded_solutions": [previous]}])["job_id"]
    require(client.wait(next_job)["items"][0]["state"] == "completed", "next optimal generator did not complete")
    next_solution = client.call("results", job_id=next_job)["results"][0]["solution"]
    require(next_solution["formula"] != previous, "generate-direction excluded formula was repeated")
    require(next_solution["optimality_proven"] == (next_solution["turns"] == 4), "next generator false optimal marker")
    next_replay = client.call("apply", request={"scramble": ""}, moves=next_solution["formula"])
    target = client.call("validate", request={"mode": "optimal", "scramble": "R U R' U'"})
    require(next_replay["facelets"] == target["facelets"], "next optimal generator did not generate its exact target")
    hard_word = "R U2 F L2 D B' R2 F' D2 L U B2 R' F2 U' L2 B D R2 F"
    inverse_word = " ".join(token if token.endswith("2") else token[:-1] if token.endswith("'") else token + "'"
                            for token in reversed(hard_word.split()))
    opt_cancel = client.call("submit", items=[{"mode": "optimal", "scramble": hard_word,
                                              "initial_solution": inverse_word, "time_limit_ms": 0}])["job_id"]
    deadline = time.monotonic() + 5
    while True:
        active = client.call("status", job_id=opt_cancel)
        if "depth" in active["items"][0]["progress"]:
            break
        require(not active["done"] and time.monotonic() < deadline, "optimal search did not report active depth")
        time.sleep(0.005)
    client.call("cancel", job_id=opt_cancel)
    ended = client.wait(opt_cancel)
    require(ended["items"][0]["stop_reason"] == "cancelled", "running optimal search did not cancel")
    retained = client.call("results", job_id=opt_cancel)["results"]
    require(len(retained) == 1 and not retained[0]["solution"]["optimality_proven"], "cancelled optimal lost candidate or falsely proved optimality")

    hard = {"mode": "formula", "scramble": "R U R' U R U2 R' F R U R' U' F'",
            "move_symbols": "URFDLBurfdlbMESxyz", "max_turns": 30, "max_results": 0,
            "node_limit": 0, "time_limit_ms": 0}
    cancelled = client.call("submit", items=[{"id": "active", **hard}, {"id": "queued", **hard}], parallelism=1)["job_id"]
    client.call("cancel", job_id=cancelled)
    stopped = client.wait(cancelled, 10)
    require(all(i["state"] == "cancelled" for i in stopped["items"]), "cancel did not stop queued and active items")
    second = client.call("submit", items=[{"mode": "two_phase", "scramble": "F2"}])["job_id"]
    require(client.wait(second)["items"][0]["state"] == "completed", "engine could not restart after cancel")

    # Omit all four limits: the search must stream a verified first result and
    # keep enumerating deeper layers until explicitly cancelled.
    unlimited = client.call("submit", items=[{"mode": "formula", "scramble": "R", "move_symbols": "UR",
        "modulo_u": False, "heuristic": "none"}], parallelism=1)["job_id"]
    deadline = time.monotonic() + 5
    while True:
        active = client.call("status", job_id=unlimited)
        if active["result_count"] > 0 and active["items"][0]["progress"].get("depth_start_count", 0) >= 2:
            break
        require(not active["done"] and time.monotonic() < deadline, "unlimited formula search stopped or did not stream")
        time.sleep(0.005)
    first_page = client.call("results", job_id=unlimited, limit=1)
    require(not first_page["done"] and first_page["results"][0]["solution"]["optimality_proven"],
            "first proven layer was not streamed while deeper search continued")
    client.call("cancel", job_id=unlimited)
    unlimited_status = client.wait(unlimited)
    require(unlimited_status["items"][0]["stop_reason"] == "cancelled", "unlimited formula search ignored cancellation")
    unlimited_rows = client.call("results", job_id=unlimited, limit=1000)
    require(unlimited_rows["results"][:1] == first_page["results"], "cancellation changed already persisted formula")
    require(unlimited_status["items"][0]["summary"]["results"] == unlimited_status["result_count"],
            "stream-only core lost result count")
    require([json.loads(line) for line in Path(unlimited_rows["result_file"]).read_text(encoding="utf-8").splitlines()] == unlimited_rows["results"],
            "JSONL-indexed paging differs from stored formulas")

    mono = [[0]*9] + [[5]*9 for _ in range(4)]
    mixed = [[0]*9, [5, 5, 5, 0, 0, 0, 0, 0, 0]] + [[5]*9 for _ in range(3)]
    enabled = [[True]*5 for _ in range(6)]
    disabled_u = [[False]*5, *enabled[1:]]
    validation = client.call("validate", request={"mode": "template", "templates": mono})
    require(validation["result_kind"] == "cube_state" and not validation["search_started"], "template validation searched or claimed a formula")
    require(validation["allowed_templates"] == enabled, "URFDLB template default matrix mismatch")
    for wrong in [
        {"templates": [[0]*9]*4}, {"templates": [[6]*9]*5}, {"allowed_templates": [[1]*5]*6},
        {"direction": "solve"}, {"scramble": ""}, {"generator_options": {}}, {"continuous": 1},
        {"find_generators": True, "generator_options": {"modulo_u": True}},
    ]:
        client.call("validate", expect_error=True, request={"mode": "template", "templates": mono, **wrong})
    template_items = [
        {"id": "states", "mode": "template", "templates": mixed, "allowed_templates": enabled, "max_results": 3},
        {"id": "continuous", "mode": "template", "templates": mono, "continuous": True, "max_results": 0},
        {"id": "empty", "mode": "template", "templates": [[5]*9]*5},
        {"id": "no-u", "mode": "template", "templates": mono, "allowed_templates": disabled_u},
        {"id": "generators", "mode": "template", "templates": mixed, "max_results": 3, "find_generators": True,
         "generator_options": {"max_turns": 30, "target_turns": 20, "max_phase1_turns": 20, "time_limit_ms": 1000, "node_limit": 0}},
        {"id": "generator-limited", "mode": "template", "templates": mixed, "max_results": 3,
         "find_generators": True, "generator_options": {"max_turns": 0}},
        {"id": "node-limited", "mode": "template", "templates": mixed, "max_results": 0, "node_limit": 1},
        {"id": "time-limited", "mode": "template", "templates": mixed, "max_results": 0, "node_limit": 0, "time_limit_ms": 1},
        {"id": "template-invalid", "mode": "template", "templates": [[False]*9]*5},
    ]
    template_job = client.call("submit", items=template_items, parallelism=3)["job_id"]
    template_status = client.wait(template_job)
    template_states = {item["item_id"]: item for item in template_status["items"]}
    require(template_states["template-invalid"]["state"] == "invalid", "template invalid item not isolated")
    require(template_states["states"]["stop_reason"] == "result_limit", "template state limit missing")
    require(template_states["node-limited"]["stop_reason"] == "node_limit", "template node limit missing")
    require(template_states["time-limited"]["stop_reason"] == "time_limit", "template time limit missing")
    for key in ("continuous", "empty", "no-u"):
        require(template_states[key]["summary"]["search_complete"], "small template constraints not exhausted")
    require(template_states["empty"]["results"] == template_states["no-u"]["results"] == 0, "unused/unavailable templates must be valid empty searches")
    cursor, template_rows = 0, []
    while True:
        page = client.call("results", job_id=template_job, cursor=cursor, limit=2)
        template_rows.extend(page["results"])
        require(page["next_cursor"] == cursor+len(page["results"]), "template pagination gap")
        cursor = page["next_cursor"]
        if not page["has_more"]:
            break
    template_by_item = {}
    for row in template_rows:
        state = row["solution"]
        template_by_item.setdefault(row["item_id"], []).append(state)
        require(state["kind"] == "cube_state" and state["verified"], "template result kind/verification missing")
        require(not any(key in state for key in ("formula", "moves", "turns", "actions")), "cube state disguised as a zero-step formula")
        legal = client.call("validate", request={"mode": "two_phase", "pattern": state["pattern"]})
        require(legal["facelets"] == state["facelets"], "template state is illegal or serializes inconsistently")
        if "generator" in state:
            generator = state["generator"]
            replay = client.call("apply", request={"scramble": ""}, moves=generator["formula"])
            require(replay["facelets"] == state["facelets"] == generator["terminal_facelets"], "template generator does not generate exact matched state")
            require(generator["turns"] == sum(action["turn_cost"] for action in generator["actions"]), "template generator counter mismatch")
    require(len(template_by_item["states"]) == 3 and all("generator" not in state for state in template_by_item["states"]), "disabled find_generators performed hidden search")
    require(any(state["generator"]["turns"] > 0 for state in template_by_item["generators"]), "only trivial template generator exercised")
    require(any("generator" not in state and not state["generator_search"]["solved"] for state in template_by_item["generator-limited"]), "generator budget lost matching states")
    require([json.loads(line) for line in Path(page["result_file"]).read_text(encoding="utf-8").splitlines()] == template_rows,
            "persisted template results differ from paged results")
    queued_templates = client.call("submit", items=[{"id": str(n), "mode": "template", "templates": mixed,
        "max_results": 0, "time_limit_ms": 0, "node_limit": 0} for n in range(50)], parallelism=1)["job_id"]
    client.call("cancel", job_id=queued_templates)
    cancelled_templates = client.wait(queued_templates)
    require(any(item["state"] == "cancelled" for item in cancelled_templates["items"]), "queued template jobs ignored cancellation")
    print(json.dumps({"passed": True, "checks": checks, "batch_results": len(rows)}, indent=2))
finally:
    client.close()
