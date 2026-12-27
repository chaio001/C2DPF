"""Short ChampSim checks for the local four-window MAB."""
from pathlib import Path
import os, json, subprocess, tempfile, struct

root = Path(__file__).resolve().parents[2]


def run(arm, rate=800):
    binary = root / "bin" / f"1C.ddr{rate:04d}.llc-artemis-active-{'4dist' if arm is None else 'mab'}"
    env = {k:v for k,v in os.environ.items() if not k.startswith("ARTEMIS_MAB_")}
    env.update(ARTEMIS_MAB_EPOCH="800", ARTEMIS_MAB_LOG="1", ARTEMIS_MAB_FORCE_ARM=str(arm))
    with tempfile.TemporaryDirectory() as tmp:
        # A repeating instruction with sequential loads on fresh pages.
        trace = str(Path(tmp) / 'sequential.trace')
        with open(trace, 'wb') as stream:
            for i in range(65000):
                stream.write(struct.pack('<Q8B6Q',0x400000,*([0]*8),0,0,0x1000000+i*64,0,0,0))
        output = subprocess.check_output([binary,"--warmup-instructions","10000","--simulation-instructions","51000",
                                          "--json","stats.json",trace],cwd=tmp,env=env,text=True)
        roi = json.loads((Path(tmp)/"stats.json").read_text())[0]["roi"]
    if arm is None:
        return roi
    lines = output.splitlines()
    data, = [json.loads(s.split(" ",1)[1]) for s in lines if s.startswith("ARTEMIS_ACTIVE_MAB_STATS ")]
    events = [json.loads(s.split(" ",1)[1]) for s in lines if s.startswith("ARTEMIS_MAB_EPOCH ")]
    m = data["mab"]
    stats = data["roi"]
    print(rate,arm,m["cycles"],roi["cores"][0]["cycles"],stats["issued_by_distance"],stats["positive_updates"],flush=True)
    n, tail = divmod(stats["decisions"], 800)
    assert n >= 8 and len(events) == m["completed_epochs"] == n
    assert m["partial_llc_loads"] == tail and m["epoch_llc_loads"] == 800
    assert all(e["llc_loads"] == 800 and e["measurable"] for e in events)
    assert sum(m["updates_by_arm"]) == n - 1
    expected = [0] * 7
    for e in events:
        expected[e["arm"]] += 800
    expected[events[-1]["next_arm"]] += tail
    assert expected == m["decisions_by_arm"]
    assert abs(m["cycles"]-roi["cores"][0]["cycles"])<=1
    assert events[0]["credited_arm"]==-1
    for a,b in zip(events,events[1:]):
        assert b["credited_arm"]==a["arm"] and b["credited_ipc"]==a["ipc"] and a["next_arm"]==b["arm"]
    assert sum(m["issued_by_arm"])==sum(stats["issued_by_distance"])==roi["LLC"]["prefetch issued"]
    assert stats["trained_decisions"]>0
    if arm>=0:
        assert all(e["arm"]==arm for e in events)
        assert all(not n or (m["masks"][arm] & (1<<i)) for i,n in enumerate(stats["issued_by_distance"]))
    else:
        assert len({e["arm"] for e in events[:7]})==7
        assert all(e["next_arm"]==e["ucb"].index(max(e["ucb"])) for e in events[7:])
    return roi


if __name__=="__main__":
    baseline=run(None)
    full=run(6)
    assert full["LLC"]["prefetch issued"]>0
    assert baseline["cores"][0]["cycles"]==full["cores"][0]["cycles"]
    assert baseline["LLC"]["prefetch issued"]==full["LLC"]["prefetch issued"]
    for arm in [0,1,2,3,4,5,-1]:
        run(arm)
    for rate in [1600,3200,4800]:
        run(-1,rate)
    print("PASS")
