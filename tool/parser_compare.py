"""Compare parser benchmark TSV runs by script path and host registry."""
import argparse
from pathlib import Path
from statistics import median

def read(path):
    data = {}
    for row in path.read_text(encoding="utf-8-sig").splitlines():
        columns = row.split("\t")
        if len(columns) != 11:
            raise ValueError(f"invalid record {path}: {row[:150]}")
        key = tuple(columns[:2])
        if key in data:
            raise ValueError(f"duplicate record {path}: {key}")
        data[key] = (tuple(columns[2:6]), tuple(map(int, columns[6:])))
    if not data:
        raise ValueError(f"empty report {path}")
    return data


def metrics(rows):
    include, front, lex, calls, peak = zip(*rows, strict=True)
    return (sum(include), sum(front), sum(lex), sum(front)-sum(lex), sum(calls), max(peak))


def aggregate(runs, selected):
    samples = [metrics([run[k][1] for k in selected]) for run in runs]
    return tuple(map(median,zip(*samples,strict=True)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", nargs="+", type=Path, required=True)
    parser.add_argument("--after", nargs="+", type=Path, required=True)
    parser.add_argument("--single", action="store_true", help="Report the slowest baseline script per game")
    args = parser.parse_args()
    folders = args.before + args.after
    names = set(f.name for f in folders[0].glob("*.tsv"))
    if not names or any(set(f.name for f in d.glob("*.tsv")) != names for d in folders):
        raise ValueError("different suite inventories")
    differences = set()
    total = [dict() for _ in folders]
    print("game\tok\tfailed_paths\tattempts\tversion\tinclude_ms\tfront_ms\tlex_ms\tresidual_ms\tallocations\tpeak_bytes")
    for name in sorted(names) + ["total"]:
        runs = [read(d/name) for d in folders] if name != "total" else total
        base = runs[0]
        if name != "total":
            for dest, run in zip(total, runs, strict=True):
                dest.update({(name, *key): value for key, value in run.items()})
            for folder, run in zip(folders[1:],runs[1:],strict=True):
                for key in base.keys() | run.keys():
                    a = base.get(key, (None,))[0]
                    b = run.get(key, (None,))[0]
                    if a != b and (name,key) not in differences:
                        print(f"DIFF\t{name}\t{key}\t{folder}\t{a}\t{b}")
                        differences.add((name,key))
        ok = [k for k in base if base[k][0][0]=='ok' and all(k in r and r[k][0]==base[k][0] for r in runs)]
        paths = {k[:-1] for k in base}
        title = Path(name).stem
        failures = len(paths) - len(ok)
        attempts = len(base)
        if args.single and ok:
            key = max(ok, key=lambda k: aggregate(runs[:len(args.before)], [k])[1])
            title += "/" + "/".join(key)
            ok, failures, attempts = [key], 0, 1
        for label, group in (("before",runs[:len(args.before)]),("after",runs[len(args.before):])):
            if not ok:
                continue
            values=aggregate(group,ok)
            if values[1]<=0 or values[2]<=0 or values[4]<=0:
                raise ValueError(f"missing instrumentation for {name} {label}")
            print(title,len(ok),failures,attempts,label,
                  *(f"{ms/1e6:.3f}" for ms in values[:4]),*values[4:],sep="\t")
    if differences:
        raise SystemExit(f"{len(differences)} unique changed records")


if __name__ == "__main__":
    main()
