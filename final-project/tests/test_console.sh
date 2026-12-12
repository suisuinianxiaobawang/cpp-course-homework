#!/bin/sh
set -eu

program=${1:-./build/timetable}
fixtures=$(CDPATH= cd "$(dirname "$0")/../data" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/timetable-console.XXXXXX")
trap 'rm -rf "$work"' 0
trap 'exit 1' HUP INT TERM

expect_text() {
    if ! grep -Fq "$2" "$1"; then
        printf '测试失败，缺少预期内容 %s\n' "$2" >&2
        cat "$1" >&2
        exit 1
    fi
}

if ! "$program" >"$work/session.log" 2>&1 <<EOF
abc
99
4
$fixtures/normal.tsv
6
8
4
$work/missing.tsv
7
0
8
9
$work/schedule.tsv
5
$work/saved.tsv
0
EOF
then
    cat "$work/session.log" >&2
    exit 1
fi

expect_text "$work/session.log" '整数'
expect_text "$work/session.log" '请输入 0 到'
expect_text "$work/session.log" '数据已加载'
expect_text "$work/session.log" '排课成功'
expect_text "$work/session.log" '操作失败'
expect_text "$work/session.log" 'missing.tsv'
expect_text "$work/session.log" '高级语言程序设计'
expect_text "$work/session.log" '课表已导出'
expect_text "$work/session.log" '数据已保存'
checks=$(grep -Fc '检查通过' "$work/session.log")
if [ "$checks" -ne 2 ]; then
    printf '测试失败，加载异常前后均应能检查原课表\n' >&2
    cat "$work/session.log" >&2
    exit 1
fi
expect_text "$work/schedule.tsv" '高级语言程序设计'

if ! "$program" "$work/saved.tsv" >"$work/reload.log" 2>&1 <<EOF
6
8
9
$work/reloaded.tsv
0
EOF
then
    cat "$work/reload.log" >&2
    exit 1
fi

expect_text "$work/reload.log" '数据已加载'
expect_text "$work/reload.log" '排课成功'
expect_text "$work/reload.log" '检查通过'
cmp "$work/schedule.tsv" "$work/reloaded.tsv"
printf '[通过] 控制台菜单、异常加载、课表查询导出及保存重读\n'

if ! "$program" "$fixtures/normal.tsv" >"$work/edit.log" 2>&1 <<EOF
6
2
5
3




8
2
5
3
离散数学调整



8
6
4
$fixtures/tight.tsv

7
3
5
$work/nonexistent/failed.tsv
0

5
$work/edited.tsv
0
EOF
then
    cat "$work/edit.log" >&2
    exit 1
fi

expect_text "$work/edit.log" '资料未修改'
expect_text "$work/edit.log" '检查通过'
expect_text "$work/edit.log" '请先运行自动排课'
expect_text "$work/edit.log" '离散数学调整'
expect_text "$work/edit.log" '放弃修改并加载其他数据'
expect_text "$work/edit.log" '放弃修改并退出'
expect_text "$work/edited.tsv" "$(printf 'course\t3\t离散数学调整\t1\t2\t2,3')"
printf '[通过] 修改时保留其余字段，无改动保留课表，保存失败后保护当前修改\n'

# 在常规样例中试调高等数学，核验原课表仍然有效。
"$program" "$fixtures/normal.tsv" >"$work/trial.log" <<EOF
6
10
1
1
2
8
0
EOF
expect_text "$work/trial.log" '教室冲突'
expect_text "$work/trial.log" '容量不足'
expect_text "$work/trial.log" '检查通过'
