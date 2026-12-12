"""文件格式和约束检查由同一个 C++ 核心负责。"""
import csv
import io
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIELDS = {
    "slot": ["编号", "名称"],
    "teacher": ["编号", "名称", "可用时段"],
    "group": ["编号", "名称", "人数", "可用时段"],
    "room": ["编号", "名称", "容量", "可用时段"],
    "course": ["编号", "名称", "教师编号", "班级编号", "可用时段"],
}


def calculate(raw):
    with tempfile.TemporaryDirectory(prefix="timetable-") as tmp:
        source, clean, output = (Path(tmp, name) for name in ("in.tsv", "data.tsv", "out.tsv"))
        source.write_bytes(raw)
        try:
            result = subprocess.run(
                [ROOT / "build/web_solver", source, clean, output], capture_output=True,
                text=True, encoding="utf-8", errors="replace", timeout=8,
            )
        except subprocess.TimeoutExpired as error:
            raise ValueError("搜索超过 8 秒，尚未确定是否有解。请缩小规模或收紧时段限制。") from error
        if result.returncode:
            raise ValueError(result.stderr.strip() or "排课进程未能完成。")
        normalized = clean.read_bytes()
        try:
            lines = normalized.decode("utf-8").split("\n")
        except UnicodeDecodeError as error:
            raise ValueError("请将数据文件保存为 UTF-8 编码后再导入。") from error
        records = {kind: [] for kind in FIELDS}
        for line in lines[1:]:
            if line:
                kind, *values = line.split("\t")
                fields = FIELDS[kind]
                if len(values) != len(fields):
                    raise ValueError("排课数据字段数有误。")
                records[kind].append(dict(zip(fields, values)))
        export = output.read_bytes() if output.exists() else None
        rows = list(csv.DictReader(io.StringIO(export.decode("utf-8")), delimiter="\t",
                                   quoting=csv.QUOTE_NONE)) if export is not None else []
        return dict(records=records, export=export, rows=rows, raw=normalized, nodes=int(result.stdout))


def serialize(records):
    lines = ["TIMETABLE\t1"]
    for kind, fields in FIELDS.items():
        for row in records[kind]:
            cells = [str(row.get(key, "")) for key in fields]
            if any(any(ch in cell for ch in "\t\r\n") for cell in cells):
                raise ValueError("单元格内不能含有制表符或换行。")
            lines.append("\t".join([kind, *cells]))
    return ("\n".join(lines) + "\n").encode("utf-8")

def check_trial(request):
    if not isinstance(request, dict) or not isinstance(request.get("raw"), str):
        raise ValueError("缺少排课资料。")
    placements = request.get("placements")
    if not isinstance(placements, list):
        raise ValueError("缺少待验证的课表。")
    lines = []
    for row in placements:
        if not isinstance(row, list) or len(row) != 3 or any(type(i) is not int for i in row):
            raise ValueError("每条安排需要课程、时段和教室三个整数编号。")
        lines.append(" ".join(map(str, row)))
    with tempfile.TemporaryDirectory(prefix="timetable-check-") as tmp:
        source = Path(tmp, "data.tsv")
        source.write_text(request["raw"], encoding="utf-8")
        try:
            result = subprocess.run([ROOT / "build/web_solver", "--check", source],
                                    input="\n".join(lines), capture_output=True,
                                    text=True, encoding="utf-8", timeout=8)
        except subprocess.TimeoutExpired as error:
            raise ValueError("检查超时，尚未完成课表验证。") from error
        if result.returncode:
            raise ValueError(result.stderr.strip() or "课表检查失败。")
        return {"errors": result.stdout.rstrip("\n").split("\n") if result.stdout else []}
