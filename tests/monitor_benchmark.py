"""Local read benchmark. Pass the directory containing the local login JSON."""
from concurrent.futures import ThreadPoolExecutor
import json
from math import ceil
from pathlib import Path
import sys
from time import perf_counter
from urllib.request import build_opener, ProxyHandler, Request


def call(path, token=None, body=None):
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    data = json.dumps(body).encode() if body is not None else None
    request = Request("http://127.0.0.1:18880/api/" + path, data, headers)
    with build_opener(ProxyHandler({})).open(request, timeout=10) as response:
        if response.status != 200:
            raise ValueError("unexpected status")
        return json.load(response)


def main(directory):
    accounts = json.loads((directory / "本机登录信息.local.json").read_text(encoding="utf-8-sig"))
    token = call("login", body=accounts["viewer"])["token"]
    paths = ["cameras", "events?page=1&size=10", "recordings?page=1&size=10"]

    def sample(path):
        start = perf_counter()
        try:
            rows = call(path, token)[path.split("?")[0]]
            if isinstance(rows, list):
                return (perf_counter() - start) * 1000, len(rows)
        except (OSError, ValueError, KeyError, TypeError):
            pass
        return None, None

    try:
        warm = [sample(path)[1] for path in paths]
        if None in warm:
            raise RuntimeError("warmup failed")
        with ThreadPoolExecutor(max_workers=4) as pool:
            start = perf_counter()
            results = list(pool.map(sample, paths * 24))
            elapsed = perf_counter() - start
        times = sorted(ms for ms, _ in results if ms is not None)
        n = len(times)
        report = dict(workers=4, warmup_rows=warm, successes=n, failures=len(results)-n,
                      seconds=round(elapsed, 4), requests_per_second=round(n/elapsed, 2))
        for p in (50, 95):
            report[f"p{p}_ms"] = round(times[ceil(n*p/100)-1], 2) if n else None
        print(json.dumps(report))
        return int(n != len(results))
    finally:
        call("logout", token, {})


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1])))
