#include "storage.hpp"
#include "timetable.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace {

using namespace timetable;

struct EndOfInput {};

std::string_view trim(std::string_view value) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto first = value.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

std::string readLine(std::string_view prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) {
        throw EndOfInput{};
    }
    return std::string(trim(line));
}

int parseNumber(std::string_view input, int minimum) {
    input = trim(input);
    if (input.empty()) {
        throw std::invalid_argument("请输入整数。");
    }
    int number = 0;
    const char* end = input.data() + input.size();
    const auto result = std::from_chars(input.data(), end, number);
    if (result.ec != std::errc{} || result.ptr != end || number < minimum) {
        throw std::invalid_argument("请输入不小于 " + std::to_string(minimum) + " 的整数。");
    }
    return number;
}

int readNumber(const char* prompt, int minimum = 1) {
    return parseNumber(readLine(prompt), minimum);
}

std::vector<int> parseAvailability(std::string_view line) {
    if (line == "*") {
        return {};
    }

    std::vector<int> slots;
    for (;;) {
        const auto comma = line.find(',');
        slots.push_back(parseNumber(line.substr(0, comma), 1));
        if (comma == std::string_view::npos) {
            return slots;
        }
        line.remove_prefix(comma + 1);
    }
}

std::string formatAvailability(const std::vector<int>& slots) {
    if (slots.empty()) {
        return "全部";
    }
    std::string text = std::to_string(slots.front());
    for (std::size_t index = 1; index < slots.size(); ++index) {
        text += "," + std::to_string(slots[index]);
    }
    return text;
}

std::string readField(std::string_view label, std::string_view current) {
    std::string prompt(label);
    if (!current.empty()) {
        prompt += " [" + std::string(current) + "，回车保留]";
    }
    auto input = readLine(prompt + "：");
    return input.empty() ? std::string(current) : input;
}

class RecordEdit {
public:
    void readName(std::string& value) {
        auto input = readField("名称", value);
        if (input.empty()) {
            throw std::invalid_argument("名称不能为空。");
        }
        assign(value, std::move(input));
    }

    void readPositive(const char* label, int& value) {
        const auto input = readField(label, value > 0 ? std::to_string(value) : "");
        assign(value, parseNumber(input, 1));
    }

    void readSlots(std::vector<int>& value) {
        const auto input = readField("可用时段（逗号分隔，* 表示全部）",
                                     value.empty() ? "*" : formatAvailability(value));
        assign(value, parseAvailability(input));
    }

    bool changed() const {
        return changed_;
    }

private:
    bool changed_ = false;

    template <typename Value>
    void assign(Value& field, Value value) {
        if (field != value) {
            field = std::move(value);
            changed_ = true;
        }
    }
};

std::string readPath(const char* prompt) {
    auto path = readLine(prompt);
    if (path.empty()) {
        throw std::invalid_argument("文件路径不能为空。");
    }
    return path;
}

template <typename Records>
auto findById(Records& records, int id) {
    return std::find_if(records.begin(), records.end(),
                        [id](const auto& record) { return record.id == id; });
}

template <typename Record>
const Record& getRecord(const std::vector<Record>& records, int id) {
    const auto found = findById(records, id);
    if (found == records.end()) {
        throw std::runtime_error("找不到编号 " + std::to_string(id) + "。");
    }
    return *found;
}

template <typename Record, typename ReadFields>
bool editRecord(std::vector<Record>& records, int id, ReadFields readFields) {
    const auto existing = findById(records, id);
    Record record{};
    record.id = id;
    if (existing != records.end()) {
        record = *existing;
    }
    RecordEdit edit;
    edit.readName(record.name);
    readFields(record, edit);
    if (existing == records.end()) {
        records.push_back(std::move(record));
        return true;
    }
    if (edit.changed()) {
        *existing = std::move(record);
    }
    return edit.changed();
}

template <typename Record>
void eraseRecord(std::vector<Record>& records, int id) {
    const auto found = findById(records, id);
    if (found == records.end()) {
        throw std::invalid_argument("找不到要删除的编号。");
    }
    records.erase(found);
}

template <typename Records, typename PrintRecord>
void listRecords(const char* title, const Records& records, PrintRecord printRecord) {
    std::cout << '\n' << title << "（" << records.size() << " 条）\n";
    for (const auto& record : records) {
        std::cout << "  " << record.id << "  " << record.name;
        printRecord(record);
        std::cout << '\n';
    }
}

void printScheduleReport(const std::vector<std::string>& errors) {
    if (errors.empty()) {
        std::cout << "检查通过，课表完整且符合所有约束。\n";
    } else {
        for (const auto& error : errors) {
            std::cout << "  " << error << '\n';
        }
    }
}

class Console {
public:
    explicit Console(Data data) : data_(std::move(data)) {}

    void run() {
        for (;;) {
            std::cout << "\n课程排课系统";
            if (unsaved_) {
                std::cout << "（有未保存的修改）";
            }
            std::cout << "\n1. 查看资料      2. 新增或修改资料  3. 删除资料\n"
                         "4. 加载数据      5. 保存数据        6. 自动排课\n"
                         "7. 查询课表      8. 检查课表        9. 导出课表\n"
                         "10. 试调检查     0. 退出\n";
            try {
                switch (readNumber("请选择：", 0)) {
                    case 0:
                        if (confirmDiscard("退出")) {
                            return;
                        }
                        break;
                    case 1: listData(); break;
                    case 2: editData(); break;
                    case 3: deleteData(); break;
                    case 4: load(); break;
                    case 5: save(); break;
                    case 6: generate(); break;
                    case 7: query(); break;
                    case 8: printScheduleReport(checkSchedule(data_, requireSchedule())); break;
                    case 9: exportResult(); break;
                    case 10: tryPlacement(); break;
                    default: std::cout << "请输入 0 到 10。\n"; break;
                }
            } catch (const EndOfInput&) {
                std::cout << '\n';
                if (unsaved_) {
                    std::cout << "输入结束，修改尚未保存。\n";
                }
                return;
            } catch (const std::exception& error) {
                std::cout << "操作失败：" << error.what() << '\n';
            }
        }
    }

private:
    Data data_;
    std::optional<std::vector<Placement>> schedule_;
    bool unsaved_ = false;

    void listData() const {
        listRecords("时段", data_.slots, [](const Slot&) {});
        listRecords("教师", data_.teachers, [](const Teacher& teacher) {
            std::cout << "  可用时段 " << formatAvailability(teacher.availableSlots);
        });
        listRecords("班级", data_.groups, [](const StudentGroup& group) {
            std::cout << "  人数 " << group.size << "  可用时段 "
                      << formatAvailability(group.availableSlots);
        });
        listRecords("教室", data_.rooms, [](const Room& room) {
            std::cout << "  容量 " << room.capacity << "  可用时段 "
                      << formatAvailability(room.availableSlots);
        });
        listRecords("课程", data_.courses, [](const Course& course) {
            std::cout << "  教师编号 " << course.teacherId << "  班级编号 " << course.groupId
                      << "  可用时段 " << formatAvailability(course.availableSlots);
        });
    }

    int readRecordKind() const {
        const int kind = readNumber("资料类型（1 时段，2 教师，3 班级，4 教室，5 课程）：");
        if (kind > 5) {
            throw std::invalid_argument("请输入 1 到 5。");
        }
        return kind;
    }

    void applyEdit(Data data) {
        const auto errors = validateData(data);
        if (!errors.empty()) {
            throw std::invalid_argument(errors.front());
        }
        data_ = std::move(data);
        schedule_.reset();
        unsaved_ = true;
    }

    void editData() {
        const int kind = readRecordKind();
        const int id = readNumber("编号（相同编号会更新原记录）：");
        auto data = data_;
        bool changed = false;
        switch (kind) {
            case 1:
                changed = editRecord(data.slots, id, [](Slot&, RecordEdit&) {});
                break;
            case 2:
                changed = editRecord(data.teachers, id, [](Teacher& teacher, RecordEdit& edit) {
                    edit.readSlots(teacher.availableSlots);
                });
                break;
            case 3:
                changed = editRecord(data.groups, id, [](StudentGroup& group, RecordEdit& edit) {
                    edit.readPositive("班级人数", group.size);
                    edit.readSlots(group.availableSlots);
                });
                break;
            case 4:
                changed = editRecord(data.rooms, id, [](Room& room, RecordEdit& edit) {
                    edit.readPositive("教室容量", room.capacity);
                    edit.readSlots(room.availableSlots);
                });
                break;
            case 5:
                changed = editRecord(data.courses, id, [](Course& course, RecordEdit& edit) {
                    edit.readPositive("教师编号", course.teacherId);
                    edit.readPositive("班级编号", course.groupId);
                    edit.readSlots(course.availableSlots);
                });
                break;
        }
        if (changed) {
            applyEdit(std::move(data));
            std::cout << "资料已更新。可在菜单保存到文件。\n";
        } else {
            std::cout << "资料未修改。\n";
        }
    }

    void deleteData() {
        const int kind = readRecordKind();
        const int id = readNumber("要删除的编号：");
        auto data = data_;
        switch (kind) {
            case 1: eraseRecord(data.slots, id); break;
            case 2: eraseRecord(data.teachers, id); break;
            case 3: eraseRecord(data.groups, id); break;
            case 4: eraseRecord(data.rooms, id); break;
            case 5: eraseRecord(data.courses, id); break;
        }
        applyEdit(std::move(data));
        std::cout << "记录已删除。\n";
    }

    void load() {
        auto data = loadData(readPath("加载文件路径："));
        if (confirmDiscard("加载其他数据")) {
            data_ = std::move(data);
            schedule_.reset();
            unsaved_ = false;
            std::cout << "数据已加载。\n";
        }
    }

    void save() {
        saveData(readPath("保存文件路径："), data_);
        unsaved_ = false;
        std::cout << "数据已保存。\n";
    }

    bool confirmDiscard(std::string_view action) const {
        if (!unsaved_) {
            return true;
        }
        const auto answer = readLine("修改尚未保存。输入 y 放弃修改并" + std::string(action) +
                                     "，按回车取消：");
        if (answer == "y" || answer == "Y") {
            return true;
        }
        std::cout << "已取消，保留修改。\n";
        return false;
    }

    void generate() {
        if (data_.courses.empty()) {
            throw std::invalid_argument("请先录入或加载课程。");
        }
        auto result = solve(data_);
        std::cout << "搜索节点数 " << result.nodes << '\n';
        if (!result.found) {
            schedule_.reset();
            std::cout << "已搜索全部可行分支，当前条件下无解。\n";
            return;
        }

        const auto errors = checkSchedule(data_, result.placements);
        if (!errors.empty()) {
            schedule_.reset();
            printScheduleReport(errors);
            throw std::runtime_error("生成的课表未通过检查。");
        }

        schedule_ = std::move(result.placements);
        std::cout << "排课成功，已安排 " << schedule_->size() << " 门课程。\n";
    }

    const std::vector<Placement>& requireSchedule() const {
        if (!schedule_) {
            throw std::invalid_argument("当前没有课表，请先运行自动排课。");
        }
        return *schedule_;
    }

    void tryPlacement() const {
        auto trial = requireSchedule();
        const int courseId = readNumber("要试调的课程编号：");
        auto row = std::find_if(trial.begin(), trial.end(), [courseId](const Placement& item) {
            return item.courseId == courseId;
        });
        if (row == trial.end()) {
            throw std::invalid_argument("当前课表没有该课程。");
        }
        row->slotId = readNumber("试调时段编号：");
        row->roomId = readNumber("试调教室编号：");
        printScheduleReport(checkSchedule(data_, trial));
    }

    void query() const {
        auto placements = requireSchedule();
        const int id = readNumber("输入课程编号（0 查看完整课表）：", 0);
        if (id != 0) {
            placements.erase(std::remove_if(placements.begin(), placements.end(),
                                            [id](const Placement& row) { return row.courseId != id; }),
                             placements.end());
            if (placements.empty()) {
                throw std::invalid_argument("找不到该课程的排课结果。");
            }
        }
        std::sort(placements.begin(), placements.end(), [](const Placement& first,
                                                            const Placement& second) {
            return std::tie(first.slotId, first.roomId) < std::tie(second.slotId, second.roomId);
        });
        for (const auto& row : placements) {
            const auto& course = getRecord(data_.courses, row.courseId);
            const auto& group = getRecord(data_.groups, course.groupId);
            std::cout << getRecord(data_.slots, row.slotId).name
                      << "  " << getRecord(data_.rooms, row.roomId).name
                      << "  [" << course.id << "] " << course.name
                      << "  " << getRecord(data_.teachers, course.teacherId).name
                      << "  " << group.name << "（" << group.size << " 人）\n";
        }
    }

    void exportResult() const {
        const auto& placements = requireSchedule();
        exportSchedule(readPath("课表导出路径："), data_, placements);
        std::cout << "课表已导出。\n";
    }
};

}  // namespace

int main(int argc, char* argv[]) {
    if (argc > 2) {
        std::cerr << "用法：" << argv[0] << " [数据文件路径]\n";
        return EXIT_FAILURE;
    }
    try {
        Data data;
        if (argc == 2) {
            data = loadData(argv[1]);
            std::cout << "数据已加载。\n";
        }
        Console(std::move(data)).run();
    } catch (const std::exception& error) {
        std::cerr << "启动失败：" << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
