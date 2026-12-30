"""Check counters from an opted-in device run without retaining microphone samples."""
import argparse
import json
import math
import re
import statistics
from pathlib import Path

NAME = "timbre.device.1"
SAMPLE = re.compile(r"frames (\d+)  pitch \S+ Hz  confidence \S+  host (\S+) ms  misses (\d+)  dropouts (\d+)")
SWITCH = re.compile(r"queued (Whisper|Bypass|Choir) at frame (\d+)")


def require(valid, message):
    if not valid:
        raise ValueError(message)


def counters(stderr):
    # Strip pitch and confidence from the public record.
    observations, switches = [], []
    for line in stderr.splitlines():
        if match := SAMPLE.fullmatch(line):
            frames, host, late, dropped = match.groups()
            observations.append([int(frames), float(host), int(late), int(dropped)])
        elif match := SWITCH.fullmatch(line):
            switches.append([match[1], int(match[2])])
    return observations, switches


def trial(args, stdout, stderr, code):
    observations, switches = counters(stderr)
    return dict(command=args, status=code, counters=observations, switches=switches,
                result=json.loads(stdout) if code == 0 else None,
                error=stderr.rstrip().splitlines()[-1] if code else None)


def verify_trial(row, rate):
    args = row["command"]
    mode, source, destination = args[1:4]
    require(mode in ("monitor", "loopback") and len(args) % 2 == 0, "command")
    opts = dict(zip(args[4::2], args[5::2], strict=True))
    require(opts["--arm"] == "yes" and "--record" not in opts and int(opts["--rate"]) == rate,
            "arm and capture contract")
    block = int(opts["--block"])
    require(block in (128, 256, 512), "block")
    frames = 0
    last = 0
    for count, host, late, dropped in row["counters"]:
        require(count >= frames and count % block == 0 and math.isfinite(host), "poll order")
        require(late >= last and dropped == 0, "deadline counter or dropout")
        last, frames = late, count
    require(frames > 0, "missing callback samples")
    result = row["result"]
    if row["status"]:
        require(row["status"] == 3 and result is None and mode == "loopback" and
                row["error"] == "io: no reliable loopback correlation", "unexpected failure")
        return
    require(result["mode"] == "device" and result["rate"] == rate and result["block"] == block and
            result["input"] == int(source) and result["output"] == int(destination), "route")
    require(result["frames"] >= frames and result["frames"] == result["callbacks"] * block,
            "callback clock")
    require(result["dropouts"] == 0 and result["misses"] == last == 0 and
            0 < result["max_callback_us"] < 1e6 * block / rate, "deadline")
    if mode == "monitor":
        require(result["frames"] >= int(opts["--seconds"]) * rate and result["delay_frames"] == 1024,
                "monitor duration or delay")
        require([s[0] for s in row["switches"]] == ["Whisper", "Bypass", "Choir"], "switch sequence")
        for i, (_, count) in enumerate(row["switches"], 1):
            require(i*rate <= count < (i+.5)*rate and count in [v[0] for v in row["counters"]], "switch time")
    else:
        require(result["delay_frames"] == 0 and 2*rate <= result["frames"] < 2*rate + block, "probe duration")
        lag = result["roundtrip_ms"] * rate / 1000
        require(0 < lag < rate and abs(lag-round(lag)) < .01, "probe lag")


def verify(data):
    require(data["schema"] == NAME and data["rate"] == 48000 and data["stored_audio"] is False, "schema")
    require(re.fullmatch("[a-f0-9]{40}", data["source"]) and
            re.fullmatch("[a-f0-9]{64}", data["binary_sha256"]), "source pin")
    for row in data["trials"]:
        verify_trial(row, data["rate"])
    monitors = [r for r in data["trials"] if r["command"][1] == "monitor"]
    require(len(monitors) == 1 and monitors[0]["command"][2:4] == ["1", "2"], "physical route")
    monitor = monitors[0]["result"]
    require(monitor["frames"] >= 2880000, "60 second monitor")
    matrix = {}
    for block in [128, 256, 512]:
        trials = [r["result"]["roundtrip_ms"] for r in data["trials"] if r["command"][1:4] ==
                  ["loopback", "3", "3"] and r["result"]["block"] == block]
        require(len(trials) == 3, "virtual repeats")
        matrix[block] = dict(median_ms=statistics.median(trials), min_ms=min(trials), max_ms=max(trials))
    require(len(data["trials"]) == 11 and sum(bool(row["status"]) for row in data["trials"]) == 1,
            "trial count or missing muted probe")
    require(data["trials"][0]["command"][1:4] == ["loopback", "1", "2"] and data["trials"][0]["status"] == 3,
            "muted acoustic failure")
    require(len(data["recovery"]["runs"]) == 3, "recovery count")
    for run in data["recovery"]["runs"]:
        match = re.fullmatch(r"private duplex frames (\d+)\nremoved: device changed, refresh and re-arm\n"
                             r"rearmed frames (\d+)\n", run["stdout"])
        require(run["rc"] == 0 and match and all(int(n) >= 12000 for n in match.groups()), "recovery")
    return dict(physical_frames=monitor["frames"], physical_callbacks=monitor["callbacks"],
                virtual_ms=matrix, failures=sum(bool(row["status"]) for row in data["trials"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(json.loads(args.result.read_text())), indent=2))
