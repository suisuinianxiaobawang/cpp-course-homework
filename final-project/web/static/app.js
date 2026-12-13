"use strict";
const $ = (id) => document.getElementById(id);
const esc = (value) =>
  String(value ?? "").replace(
    /[&<>"']/g,
    (ch) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[ch],
  );
const icon = (name) => '<svg aria-hidden="true"><use href="/icons.svg#' + name + '"></use></svg>';
document.querySelectorAll("[data-icon]").forEach((el) => (el.outerHTML = icon(el.dataset.icon)));

const kinds = { course: "课程", teacher: "教师", group: "班级", room: "教室", slot: "时段" };
const fields = {
  course: ["编号", "名称", "教师编号", "班级编号", "可用时段"],
  teacher: ["编号", "名称", "可用时段"],
  group: ["编号", "名称", "人数", "可用时段"],
  room: ["编号", "名称", "容量", "可用时段"],
  slot: ["编号", "名称"],
};
const sampleNames = {
  week: "教学周示例",
  normal: "常规排课",
  tight: "资源紧张",
  impossible: "无解案例",
};
const storageKey = "course-timetable.workspace.v1";
const state = {
  data: null,
  source: "week",
  label: "教学周示例",
  page: "board",
  kind: "course",
  group: "",
  view: "grid",
  busy: false,
};
let courseById = new Map(),
  groupColors = new Map();

function notice(message) {
  $("notice").textContent = message;
  $("notice").hidden = !message;
}
function toTSV(records) {
  const lines = ["TIMETABLE\t1"];
  for (const [kind, columns] of Object.entries(fields)) {
    for (const record of records[kind]) {
      const cells = columns.map((column) => String(record[column] ?? ""));
      if (cells.some((text) => /[\r\n\t]/.test(text))) throw Error("字段不能包含制表符或换行。");
      lines.push([kind, ...cells].join("\t"));
    }
  }
  return lines.join("\n") + "\n";
}
async function load(url, raw, label, source, reset = true) {
  if (state.busy) return false;
  state.busy = true;
  $("app").inert = true;
  $("app").setAttribute("aria-busy", "true");
  const submit = $("dialog-body").querySelector("[type=submit]");
  if (submit) submit.disabled = true;
  try {
    const response = await fetch(
      url,
      raw == null
        ? {}
        : {
            method: "POST",
            headers: {
              "Content-Type": "text/plain; charset=utf-8",
              "X-Timetable-Request": "1",
            },
            body: raw,
          },
    );
    if (!response.ok) throw Error((await response.text()).slice(0, 1500) || "排课请求失败。");
    state.data = await response.json();
    state.label = label;
    state.source = source;
    if (reset) {
      selectedDay = null;
      state.group = "";
      $("search").value = "";
    }
    courseById = new Map(state.data.records.course.map((row) => [row["编号"], row]));
    groupColors = new Map(state.data.records.group.map((row, i) => [row["编号"], "c" + (i % 5)]));
    if (!groupColors.has(state.group)) state.group = "";
    notice("");
    render();
    try {
      localStorage.setItem(storageKey, JSON.stringify({ label, source, raw: state.data.raw }));
    } catch {
      notice("浏览器空间不足，请点击保存资料下载当前数据。");
    }
    return true;
  } catch (error) {
    const target = $("dialog").open && $("form-error");
    if (target) target.textContent = error.message;
    else notice(error.message);
    $("sample").value = state.source;
    return false;
  } finally {
    state.busy = false;
    $("app").inert = false;
    $("app").removeAttribute("aria-busy");
    if (submit) submit.disabled = false;
  }
}

function download(text, name) {
  if (text == null) return;
  const url = URL.createObjectURL(new Blob([text], { type: "text/tab-separated-values;charset=utf-8" }));
  const a = document.createElement("a");
  a.href = url;
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function render() {
  if (!state.data) return;
  const data = state.data,
    rec = data.records,
    board = state.page === "board";
  const valid = data.export !== null && rec.course.length > 0;
  $("board").hidden = !board;
  $("data").hidden = board;
  $("nav-board").classList.toggle("active", board);
  $("nav-data").classList.toggle("active", !board);
  $("nav-board").setAttribute("aria-pressed", board);
  $("nav-data").setAttribute("aria-pressed", !board);
  const custom = $("sample").querySelector('[value="custom"]');
  if (state.source === "custom" && !custom) $("sample").add(new Option("当前导入资料", "custom"));
  if (state.source !== "custom" && custom) custom.remove();
  if (state.source === "custom") $("sample").querySelector('[value="custom"]').text = state.label;
  $("sample").title = state.label;
  $("sample").value = state.source;
  $("page-title").textContent = board ? "教学周课表" : "资料管理";
  $("summary").innerHTML = [
    ["book", rec.course.length, "门课程"],
    ["user", rec.teacher.length, "位教师"],
    ["building", rec.room.length, "间教室"],
  ]
    .map(([symbol, count, label]) => `<span>${icon(symbol)}${count} ${label}</span>`)
    .join("");
  $("status").innerHTML = valid
    ? icon("check") + "约束检查通过"
    : rec.course.length
      ? "当前方案无解"
      : "暂无课程";
  $("status").classList.toggle("warn", !valid);
  $("export").disabled = !valid;
  const groups = [["", "全部班级"], ...rec.group.map((g) => [g["编号"], g["名称"]])];
  $("filters").innerHTML = groups
    .map(([id, name]) => {
      const marker = id ? `<span class="dot ${groupColors.get(id)}"></span>` : icon("all");
      return `<button class="filter" aria-pressed="${state.group === id}" data-group="${esc(id)}">${marker}${esc(name)}</button>`;
    })
    .join("");
  $("group-select").replaceChildren(...groups.map(([id, name]) => new Option(name, id)));
  $("group-select").value = state.group;
  if (board) renderBoard();
  else renderRecords();
}

function eventButton(row) {
  const course = courseById.get(row["课程编号"]),
    color = groupColors.get(course["班级编号"]);
  return `<button class="event ${color}" data-lesson="${esc(course["编号"])}" title="${esc(row["班级"])} · ${esc(row["时段"])}">
    <strong>${esc(row["课程"])}</strong>
    <small>
      <span>${icon("user")}${esc(row["教师"])}</span>
      <span>${icon("pin")}${esc(row["教室"])}</span>
      <span class="event-group">${icon("users")}${esc(row["班级"])}</span>
    </small>
  </button>`;
}
function table(headers, rows) {
  const heading = headers.map((label) => `<th scope="col">${esc(label)}</th>`).join("");
  const body = rows
    .map((cells) => {
      const columns = cells.map((cell, i) => `<td data-label="${esc(headers[i])}">${cell}</td>`);
      return `<tr>${columns.join("")}</tr>`;
    })
    .join("");
  return `<div class="table-scroll"><table><thead><tr>${heading}</tr></thead><tbody>${body}</tbody></table></div>`;
}
const compactBoard = window.matchMedia("(max-width: 700px)");
let selectedDay = null;
compactBoard.addEventListener("change", () => {
  if (state.data) renderBoard();
});

function renderBoard() {
  const data = state.data,
    term = $("search").value.trim().toLowerCase();
  const rows = data.rows.filter(
    (row) =>
      (!state.group || courseById.get(row["课程编号"])["班级编号"] === state.group) &&
      [row["课程"], row["教师"], row["教室"], row["班级"]].some((v) => v.toLowerCase().includes(term)),
  );
  const countLabel = $("board-foot").querySelector(".board-count");
  countLabel.textContent = `显示 ${rows.length} / ${data.records.course.length} 门课程`;
  $("nodes").textContent = `搜索节点 ${data.nodes}`;
  const slots = data.records.slot.map((s) => ({
    id: s["编号"],
    match: /^周([一二三四五六日天])\s*第\s*(\d+)\s*节$/.exec(s["名称"]),
  }));
  const gridAvailable = slots.every((s) => s.match);
  const useGrid = state.view === "grid" && gridAvailable;
  $("grid-tab").disabled = !gridAvailable;
  $("grid-tab").title = gridAvailable ? "周视图" : "当前时段名称无法按星期和节次显示";
  $("grid-tab").setAttribute("aria-pressed", useGrid);
  $("list-tab").setAttribute("aria-pressed", !useGrid);
  const empty = !data.records.course.length
    ? "当前没有课程，请到资料管理中新增。"
    : data.export === null
      ? "这些课程无法同时排入可用时段。请在资料管理中调整容量或可用时段。"
      : !rows.length
        ? "没有符合当前筛选条件的课程。"
        : "";
  if (empty) {
    $("schedule").innerHTML = '<p class="empty">' + empty + "</p>";
    return;
  }
  if (!useGrid) {
    const cols = ["时段", "课程", "教师", "班级", "教室"];
    $("schedule").innerHTML = table(
      cols,
      rows.map((row) =>
        cols.map((key) =>
          key === "课程"
            ? '<button class="text-btn" data-lesson="' +
              esc(row["课程编号"]) +
              '">' +
              esc(row[key]) +
              "</button>"
            : esc(row[key]),
        ),
      ),
    );
    return;
  }
  const cells = new Map(),
    days = new Set(),
    periods = new Set(),
    bySlot = new Map();
  for (const s of slots) {
    const day = s.match[1].replace("天", "日"),
      period = Number(s.match[2]),
      key = day + "-" + period;
    days.add(day);
    periods.add(period);
    cells.set(key, []);
    bySlot.set(s.id, key);
  }
  for (const row of rows) cells.get(bySlot.get(row["时段编号"])).push(row);
  const week = "一二三四五六日",
    ordered = [...week].filter((d) => days.has(d)),
    en = ["MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"];
  const matchingDays = ordered.filter((day) =>
    [...periods].some((period) => cells.get(day + "-" + period)?.length),
  );
  const day = ordered.includes(selectedDay) ? selectedDay : matchingDays[0];
  const visibleDays = compactBoard.matches ? [day] : ordered;
  if (compactBoard.matches) {
    const count = rows.filter((row) => bySlot.get(row["时段编号"]).startsWith(day + "-")).length;
    countLabel.textContent = "周" + day + " " + count + " 门课　·　本周符合筛选 " + rows.length + " 门";
  }
  const picker = compactBoard.matches
    ? '<div class="day-picker" aria-label="选择星期">' +
      ordered
        .map(
          (d) => '<button data-day="' + d + '" aria-pressed="' + (day === d) + '">周' + d + "</button>",
        )
        .join("") +
      "</div>"
    : "";
  let grid =
    '<div class="axis">' +
    icon("clock") +
    "节次" +
    "</div>" +
    visibleDays
      .map((d) => '<div class="day"><small>' + en[week.indexOf(d)] + "</small>星期" + d + "</div>")
      .join("");
  for (const period of [...periods].sort((a, b) => a - b)) {
    grid += `<div class="axis" aria-label="第 ${period} 节"><b>${String(period).padStart(2, "0")}</b></div>`;
    for (const day of visibleDays) {
      const list = cells.get(day + "-" + period);
      grid +=
        '<div class="cell' +
        (list ? "" : " vacant") +
        '">' +
        (list || []).map(eventButton).join("") +
        "</div>";
    }
  }
  $("schedule").innerHTML =
    picker +
    '<div class="grid-scroll"><div class="week" style="--days:' +
    visibleDays.length +
    ";--min:" +
    (62 + visibleDays.length * 125) +
    'px">' +
    grid +
    "</div></div>";
}
function renderRecords() {
  $("kinds").innerHTML = Object.entries(kinds)
    .map(
      ([k, name]) =>
        '<button class="' +
        (k === state.kind ? "selected" : "") +
        '" data-kind="' +
        k +
        '">' +
        name +
        "</button>",
    )
    .join("");
  const columns = fields[state.kind];
  const { teacher, group } = state.data.records;
  const names = {
    教师编号: new Map(teacher.map((row) => [row["编号"], row["名称"]])),
    班级编号: new Map(group.map((row) => [row["编号"], row["名称"]])),
  };
  const headers = columns.map((key) => (names[key] ? key.replace("编号", "") : key));
  const rows = state.data.records[state.kind].map((row) => {
    const cells = columns.map((key) => {
      const value = row[key];
      if (names[key]) return `${esc(names[key].get(value))} <small>#${esc(value)}</small>`;
      if (key === "可用时段" && value === "*") return "全部时段";
      return esc(value);
    });
    const id = esc(row["编号"]);
    cells.push(
      `<button data-edit="${id}">编辑</button> <button class="text-btn" data-delete="${id}">删除</button>`,
    );
    return cells;
  });
  $("records").innerHTML = table([...headers, "操作"], rows);
}
function dialog(title, body) {
  $("dialog-title").textContent = title;
  $("dialog-body").innerHTML = body;
  if (!$("dialog").open) $("dialog").showModal();
}
function showLesson(id) {
  const row = state.data.rows.find((r) => r["课程编号"] === id);
  if (!row) return;
  dialog(
    row["课程"],
    '<span class="details-tag ' +
      groupColors.get(courseById.get(id)["班级编号"]) +
      '">' +
      esc(row["班级"]) +
      '</span><dl class="facts">' +
      ["时段", "教师", "教室", "人数", "容量"]
        .map(
          (k) =>
            "<dt>" +
            k +
            "</dt><dd>" +
            esc(row[k]) +
            (k === "人数" || k === "容量" ? " 人" : "") +
            "</dd>",
        )
        .join("") +
      '</dl><button id="edit-lesson" class="primary">编辑课程</button> <button id="try-lesson">试调检查</button>',
  );
  $("edit-lesson").onclick = () => editRecord("course", id);
  $("try-lesson").onclick = () => showTrial(row);
}
function showTrial(lesson) {
  const options = (kind, selected) =>
    state.data.records[kind]
      .map(
        (row) =>
          '<option value="' +
          esc(row["编号"]) +
          '"' +
          (row["编号"] === selected ? " selected" : "") +
          ">" +
          esc(row["名称"]) +
          "</option>",
      )
      .join("");
  dialog(
    "试调 · " + lesson["课程"],
    '<form class="edit-form" id="trial-form">' +
      '<label>试调时段<select name="slot">' +
      options("slot", lesson["时段编号"]) +
      "</select></label>" +
      '<label>试调教室<select name="room">' +
      options("room", lesson["教室编号"]) +
      "</select></label>" +
      '<button class="primary" type="submit">检查试调方案</button><div role="status" id="trial-result"></div></form>',
  );
  const form = $("trial-form");
  const result = $("trial-result");
  let revision = 0;
  form.onchange = () => {
    revision++;
    result.textContent = "";
  };
  form.onsubmit = async (event) => {
    event.preventDefault();
    const current = ++revision;
    const values = new FormData(form);
    const placements = state.data.rows.map((row) => {
      const changed = row["课程编号"] === lesson["课程编号"];
      return [
        Number(row["课程编号"]),
        Number(changed ? values.get("slot") : row["时段编号"]),
        Number(changed ? values.get("room") : row["教室编号"]),
      ];
    });
    result.textContent = "正在检查…";
    try {
      const response = await fetch("/api/check", {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "X-Timetable-Request": "1",
        },
        body: JSON.stringify({ raw: state.data.raw, placements }),
      });
      if (!response.ok) throw new Error(await response.text());
      const report = await response.json();
      if (current === revision) {
        result.className = report.errors.length ? "error" : "";
        result.textContent = report.errors.length
          ? report.errors.join("\n")
          : "检查通过，该试调方案符合全部约束。";
      }
    } catch (error) {
      if (current === revision) result.textContent = error.message;
    }
  };
}
function editRecord(kind, id = null) {
  const records = state.data.records,
    old = records[kind].find((row) => row["编号"] === id);
  const next = records[kind].reduce((n, r) => Math.max(n, Number(r["编号"])), 0) + 1;
  const input = (key) => {
    const value = old?.[key] ?? (key === "编号" ? next : key === "可用时段" ? "*" : "");
    const ref = key === "教师编号" ? "teacher" : key === "班级编号" ? "group" : null;
    let field;
    if (ref)
      field =
        '<select required name="' +
        key +
        '">' +
        records[ref]
          .map(
            (r) =>
              '<option value="' +
              esc(r["编号"]) +
              '" ' +
              (r["编号"] === value ? "selected" : "") +
              ">" +
              esc(r["名称"]) +
              " · " +
              esc(r["编号"]) +
              "</option>",
          )
          .join("") +
        "</select>";
    else
      field =
        '<input required name="' +
        key +
        '" value="' +
        esc(value) +
        '" ' +
        (["编号", "人数", "容量"].includes(key) ? 'type="number" min="1" step="1" ' : "") +
        (key === "编号" && old ? "readonly" : "") +
        ">";
    return (
      "<label>" + key + (key === "可用时段" ? "（编号用逗号隔开，* 表示全部）" : "") + field + "</label>"
    );
  };
  dialog(
    (old ? "编辑" : "新增") + kinds[kind],
    '<form class="edit-form" id="form">' +
      fields[kind].map(input).join("") +
      '<p id="form-error" class="error" role="alert"></p><button class="primary" type="submit">保存并排课</button></form>',
  );
  $("form").onsubmit = async (event) => {
    event.preventDefault();
    const nextRow = Object.fromEntries(new FormData(event.target));
    const copy = structuredClone(records);
    if (old) copy[kind][copy[kind].findIndex((row) => row["编号"] === id)] = nextRow;
    else copy[kind].push(nextRow);
    try {
      if (await load("/api/schedule", toTSV(copy), state.label, state.source, false))
        $("dialog").close();
    } catch (error) {
      $("form-error").textContent = error.message;
    }
  };
}

function setPage(page) {
  state.page = page;
  render();
}
$("nav-board").onclick = () => setPage("board");
$("nav-data").onclick = () => setPage("data");
function selectGroup(id) {
  state.group = id;
  selectedDay = null;
  render();
}
$("group-select").onchange = (event) => selectGroup(event.target.value);
document.addEventListener("keydown", (event) => {
  if (event.key !== "/" || event.metaKey || event.ctrlKey || event.altKey || event.isComposing) return;
  if ($("dialog").open || state.page !== "board" || event.target.matches("input, select, textarea"))
    return;
  event.preventDefault();
  $("search").focus();
});
$("search").oninput = () => {
  selectedDay = null;
  renderBoard();
};
$("grid-tab").onclick = () => {
  state.view = "grid";
  renderBoard();
};
$("list-tab").onclick = () => {
  state.view = "list";
  renderBoard();
};
$("sample").onchange = (e) => {
  const id = e.target.value;
  if (sampleNames[id]) load("/api/sample/" + id, null, sampleNames[id], id);
};
$("solve").onclick = async () => {
  if (await load("/api/schedule", state.data.raw, state.label, state.source, false)) {
    notice(
      state.data.export === null
        ? "排课完成，当前条件下无解。"
        : "排课完成，已安排 " + state.data.rows.length + " 门课程。",
    );
  }
};
$("save").onclick = () => download(state.data.raw, "排课资料.tsv");
$("export").onclick = () => download(state.data.export, "课程表.tsv");
$("import").onclick = () => $("file").click();
$("file").onchange = async (event) => {
  const file = event.target.files[0];
  if (file && file.size <= 2 * 1024 * 1024)
    await load("/api/schedule", await file.arrayBuffer(), file.name, "custom");
  else if (file) notice("请选择不超过 2 MB 的 TSV 文件。");
  event.target.value = "";
};
$("close").onclick = () => $("dialog").close();
$("add").onclick = () => editRecord(state.kind);
$("app").addEventListener("click", (event) => {
  const b = event.target.closest("button");
  if (!b || !state.data) return;
  if (b.hasAttribute("data-group")) selectGroup(b.dataset.group);
  if (b.dataset.kind) {
    state.kind = b.dataset.kind;
    renderRecords();
  }
  if (b.dataset.day) {
    selectedDay = b.dataset.day;
    renderBoard();
  }
  if (b.dataset.lesson) showLesson(b.dataset.lesson);
  if (b.dataset.edit) editRecord(state.kind, b.dataset.edit);
  if (b.dataset.delete) {
    const kind = state.kind,
      id = b.dataset.delete,
      row = state.data.records[kind].find((r) => r["编号"] === id);
    dialog(
      "删除" + kinds[kind],
      "<p>确定删除 " +
        esc(row["名称"]) +
        '？</p><p class="error" id="form-error"></p><br><button id="confirm-delete">确认删除</button>',
    );
    $("confirm-delete").onclick = async () => {
      const copy = structuredClone(state.data.records);
      copy[kind] = copy[kind].filter((r) => r["编号"] !== id);
      if (await load("/api/schedule", toTSV(copy), state.label, state.source, false))
        $("dialog").close();
    };
  }
});
async function start() {
  let saved;
  try {
    saved = JSON.parse(localStorage.getItem(storageKey));
  } catch {
    /* 新会话 */
  }
  if (
    saved &&
    typeof saved.raw === "string" &&
    (await load("/api/schedule", saved.raw, saved.label, saved.source))
  )
    return;
  await load("/api/sample/week", null, sampleNames.week, "week");
}
start();
