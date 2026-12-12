#include "storage.hpp"
#include "timetable.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using timetable::Data;
using timetable::Placement;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Operation>
void requireThrows(Operation operation, const std::string& message) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("cpp-timetable-test-" + std::to_string(timestamp));
        require(fs::create_directory(path), "无法创建测试临时目录");
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    fs::path path;
};

std::string readText(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "无法读取测试文件 " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void writeText(const fs::path& path, const std::string& text) {
    std::ofstream output(path, std::ios::binary);
    output << text;
    output.close();
    require(static_cast<bool>(output), "无法写入测试文件 " + path.string());
}

void testFixtures(const fs::path& fixtureDirectory) {
    const Data normal = timetable::loadData(fixtureDirectory / "normal.tsv");
    const auto normalResult = timetable::solve(normal);
    require(normalResult.found, "常规案例应当有解");
    require(timetable::checkSchedule(normal, normalResult.placements).empty(),
            "常规案例生成的课表未通过独立检查");
    std::cout << "[通过] 常规案例，已排 " << normalResult.placements.size()
              << " 门课，搜索节点 " << normalResult.nodes << '\n';

    const Data tight = timetable::loadData(fixtureDirectory / "tight.tsv");
    const auto tightResult = timetable::solve(tight);
    require(tightResult.found, "资源紧张案例应当有解");
    require(timetable::checkSchedule(tight, tightResult.placements).empty(),
            "资源紧张案例生成的课表未通过独立检查");
    const auto first = std::find_if(tightResult.placements.begin(), tightResult.placements.end(),
                                    [](const Placement& item) { return item.courseId == 1; });
    require(first != tightResult.placements.end() && first->slotId == 2 && first->roomId == 1,
            "资源紧张时第 1 门课必须安排在大教室的时段 2");
    std::cout << "[通过] 资源紧张案例，已排 " << tightResult.placements.size()
              << " 门课，搜索节点 " << tightResult.nodes << '\n';

    const Data impossible = timetable::loadData(fixtureDirectory / "impossible.tsv");
    Data single = impossible;
    for (const auto& course : impossible.courses) {
        single.courses = {course};
        require(timetable::solve(single).found, "无解案例中的每门课应可单独安排");
    }
    const auto impossibleResult = timetable::solve(impossible);
    require(!impossibleResult.found && impossibleResult.placements.empty(),
            "无解案例不能返回可行课表或残留的部分课表");
    std::cout << "[通过] 无解案例，每门课单独可排，合并后无解，搜索节点 "
              << impossibleResult.nodes << '\n';
}

struct TinyChoice {
    const timetable::Slot* slot;
    const timetable::Room* room;
};

bool allows(const std::vector<int>& available, int slot) {
    return available.empty() || std::find(available.begin(), available.end(), slot) != available.end();
}

// 穷举全部时段与教室组合，仅在每套完整分配上核对约束。
bool exhaustiveFeasibility(const Data& data) {
    if (data.courses.empty()) {
        return true;
    }
    std::vector<TinyChoice> choices;
    for (const auto& slot : data.slots) {
        for (const auto& room : data.rooms) {
            choices.push_back({&slot, &room});
        }
    }
    if (choices.empty()) {
        return false;
    }
    std::size_t assignmentCount = 1;
    for (std::size_t index = 0; index < data.courses.size(); ++index) {
        assignmentCount *= choices.size();
    }

    std::vector<std::size_t> selected(data.courses.size());
    for (std::size_t assignment = 0; assignment < assignmentCount; ++assignment) {
        // 编号的每一位表示相应课程选择的一组时段和教室。
        std::size_t digits = assignment;
        for (auto& choice : selected) {
            choice = digits % choices.size();
            digits /= choices.size();
        }

        bool valid = true;
        for (std::size_t index = 0; index < data.courses.size() && valid; ++index) {
            const auto& course = data.courses[index];
            const auto teacher = std::find_if(data.teachers.begin(), data.teachers.end(),
                                              [&](const auto& item) { return item.id == course.teacherId; });
            const auto group = std::find_if(data.groups.begin(), data.groups.end(),
                                            [&](const auto& item) { return item.id == course.groupId; });
            const auto& choice = choices[selected[index]];
            const int slotId = choice.slot->id;
            valid = choice.room->capacity >= group->size && allows(choice.room->availableSlots, slotId)
                    && allows(course.availableSlots, slotId) && allows(teacher->availableSlots, slotId)
                    && allows(group->availableSlots, slotId);
            for (std::size_t other = 0; other < index && valid; ++other) {
                const auto& otherChoice = choices[selected[other]];
                const auto& otherCourse = data.courses[other];
                const bool sharedResource = otherChoice.room == choice.room || course.teacherId == otherCourse.teacherId
                                            || course.groupId == otherCourse.groupId;
                valid = otherChoice.slot != choice.slot || !sharedResource;
            }
        }
        if (valid) {
            return true;
        }
    }
    return false;
}

std::vector<int> randomAvailability(std::mt19937& random, const std::vector<timetable::Slot>& slots) {
    std::vector<int> available;
    if (random() % 2 == 0) {
        return available;
    }
    const auto mask = random();
    for (std::size_t index = 0; index < slots.size(); ++index) {
        if ((mask & (1u << index)) != 0) {
            available.push_back(slots[index].id);
        }
    }
    return available;
}

void testSolverAgainstExhaustiveSearch() {
    constexpr int caseCount = 512;
    std::mt19937 random(20261211);
    int withSolution = 0;
    for (int index = 0; index < caseCount; ++index) {
        Data data;
        data.slots = {{4, "第一节"}, {9, "第二节"}, {2, "第三节"}};
        data.slots.resize(1 + random() % 3);
        data.teachers = {{5, "教师甲", randomAvailability(random, data.slots)},
                         {2, "教师乙", randomAvailability(random, data.slots)}};
        data.groups = {{4, "一班", 30, randomAvailability(random, data.slots)},
                       {8, "二班", 45, randomAvailability(random, data.slots)}};
        data.rooms = {{7, "教室甲", 30, randomAvailability(random, data.slots)},
                      {3, "教室乙", 45, randomAvailability(random, data.slots)}};
        data.rooms.resize(random() % 3);
        const int courseCount = static_cast<int>(random() % 6);
        for (int course = 0; course < courseCount; ++course) {
            data.courses.push_back({20 - course, "课程 " + std::to_string(course + 1),
                                    data.teachers[random() % 2].id, data.groups[random() % 2].id,
                                    randomAvailability(random, data.slots)});
        }

        const auto result = timetable::solve(data);
        const auto description = "小规模随机案例 " + std::to_string(index + 1);
        require(result.found == exhaustiveFeasibility(data), description + "与穷举结果不同");
        if (result.found) {
            require(timetable::checkSchedule(data, result.placements).empty(), description + "课表未通过检查");
            ++withSolution;
        } else {
            require(result.placements.empty(), description + "无解但保留了部分课表");
        }
    }
    require(withSolution > 0 && withSolution < caseCount, "穷举对照应包含有解及无解案例");
    std::cout << "[通过] " << caseCount << " 组固定种子的微型案例与穷举结果一致，其中 "
              << withSolution << " 组有解，" << caseCount - withSolution << " 组无解\n";
}

void testRoomTimeMatching() {
    Data data;
    for (int id = 1; id <= 11; ++id) {
        data.slots.push_back({id, "时段 " + std::to_string(id)});
    }
    for (int id = 1; id <= 8; ++id) {
        data.teachers.push_back({id, "教师 " + std::to_string(id), {}});
        data.groups.push_back({id, "班级 " + std::to_string(id), 40, {}});
    }
    data.rooms = {{1, "大教室", 40, {}}, {2, "小教室", 30, {}}};
    data.courses = {{1, "固定课甲", 1, 1, {1}}, {2, "固定课乙", 2, 2, {2}}};
    for (int id = 3; id <= 6; ++id) {
        data.courses.push_back({id, "自由课 " + std::to_string(id), id, id, {2 * id - 2, 2 * id - 1}});
    }
    // 排完两门固定课，后两门冲突课程都只剩大教室的时段 3。
    data.courses.push_back({7, "冲突课程甲", 7, 7, {1, 2, 3}});
    data.courses.push_back({8, "冲突课程乙", 8, 8, {1, 2, 3}});
    const auto result = timetable::solve(data);
    require(!result.found && result.placements.empty(), "8 门课争用大教室的案例应当无解");
    require(result.nodes == 0, "教室时段匹配应在回溯前识别无解");
    std::cout << "[通过] 8 门课争用大教室的案例无解，搜索节点 " << result.nodes << '\n';
}

void testTimeDeficit() {
    Data data;
    for (int id = 1; id <= 6; ++id) data.slots.push_back({id, "时段"});
    data.rooms = {{1, "甲", 40, {}}, {2, "乙", 40, {}}};
    for (int id = 1; id <= 7; ++id) {
        data.teachers.push_back({id, "教师", {}});
        data.groups.push_back({id, "班级", 20, {}});
        data.courses.push_back({id, "课程", 1, id, {}});
    }
    const auto teacherDeficit = timetable::solve(data);
    require(!teacherDeficit.found && teacherDeficit.nodes == 0, "教师时段不足应在搜索前识别");
    for (auto& course : data.courses) {
        course.teacherId = course.id;
        course.groupId = 1;
    }
    const auto groupDeficit = timetable::solve(data);
    require(!groupDeficit.found && groupDeficit.nodes == 0, "班级时段不足应在搜索前识别");
    data.courses.pop_back();
    const auto viable = timetable::solve(data);
    require(viable.found && timetable::checkSchedule(data, viable.placements).empty(),
            "时段数恰好够用时应保留可行解");
}

void testIndependentChecker() {
    const Data data{
        {{1, "第一节"}, {2, "第二节"}},
        {{1, "教师甲", {}}, {2, "教师乙", {}}},
        {{1, "一班", 30, {}}, {2, "二班", 32, {}}},
        {{1, "教室甲", 40, {}}, {2, "教室乙", 45, {}}},
        {{1, "课程甲", 1, 1, {}}, {2, "课程乙", 2, 2, {}}}
    };
    const std::vector<Placement> valid{{1, 1, 1}, {2, 1, 2}};
    require(timetable::checkSchedule(data, valid).empty(), "两门课可以同时在不同教室上课");

    Data modified = data;
    modified.courses[1].teacherId = 1;
    const auto teacherConflicts = timetable::checkSchedule(modified, valid);
    require(std::any_of(teacherConflicts.begin(), teacherConflicts.end(), [](const auto& message) {
        return message.find("教师冲突") != std::string::npos && message.find("课程甲") != std::string::npos
               && message.find("课程乙") != std::string::npos;
    }), "教师时间冲突应指出两门课程");

    modified = data;
    modified.courses[1].groupId = 1;
    require(!timetable::checkSchedule(modified, valid).empty(), "未发现班级时间冲突");

    require(!timetable::checkSchedule(data, {{1, 1, 1}, {2, 1, 1}}).empty(),
            "未发现教室时间冲突");

    modified = data;
    modified.rooms[0].capacity = 29;
    const auto capacityErrors = timetable::checkSchedule(modified, valid);
    require(std::any_of(capacityErrors.begin(), capacityErrors.end(), [](const auto& message) {
        return message.find("容量不足") != std::string::npos && message.find("30 人") != std::string::npos
               && message.find("29 人") != std::string::npos;
    }), "容量不足应注明班级人数与教室容量");

    modified = data;
    modified.teachers[0].availableSlots = {2};
    require(!timetable::checkSchedule(modified, valid).empty(), "未检查教师可用时段");
    modified = data;
    modified.groups[0].availableSlots = {2};
    require(!timetable::checkSchedule(modified, valid).empty(), "未检查班级可用时段");
    modified = data;
    modified.rooms[0].availableSlots = {2};
    require(!timetable::checkSchedule(modified, valid).empty(), "未检查教室可用时段");
    modified = data;
    modified.courses[0].availableSlots = {2};
    require(!timetable::checkSchedule(modified, valid).empty(), "未检查课程可用时段");

    require(!timetable::checkSchedule(data, {{1, 1, 1}}).empty(), "未报告漏排课程");
    require(!timetable::checkSchedule(data, {{1, 1, 1}, {2, 1, 2}, {1, 2, 1}}).empty(),
            "未报告同一课程重复安排");
    require(!timetable::checkSchedule(data, {{1, 1, 1}, {2, 9, 2}}).empty(),
            "未报告未知时段编号");
    require(!timetable::checkSchedule(data, {{1, 1, 1}, {2, 1, 9}}).empty(),
            "未报告未知教室编号");
    require(!timetable::checkSchedule(data, {{1, 1, 1}, {2, 1, 2}, {9, 2, 1}}).empty(),
            "未报告未知课程编号");
    std::cout << "[通过] 独立检查识别冲突、容量不足、不可用时段及错误记录\n";
}

void testStorage(const fs::path& fixtureDirectory, const fs::path& temp) {
    const Data data = timetable::loadData(fixtureDirectory / "normal.tsv");
    const fs::path saved = temp / "saved.tsv";
    const fs::path resaved = temp / "resaved.tsv";
    timetable::saveData(saved, data);
    const Data restored = timetable::loadData(saved);
    timetable::saveData(resaved, restored);
    const std::string savedContents = readText(saved);
    require(savedContents == readText(resaved), "重新读取后保存的数据内容发生变化");
    require(restored.slots.size() == 4 && restored.teachers.size() == 3 && restored.groups.size() == 3
                && restored.rooms.size() == 2 && restored.courses.size() == 6,
            "重新读取后记录数量不正确");
    require(restored.slots[0].name == "周一第 1 节"
                && restored.teachers[0].availableSlots == std::vector<int>{1, 2, 3}
                && restored.groups[0].size == 48 && restored.rooms[1].capacity == 35
                && restored.courses[2].teacherId == 1 && restored.courses[2].groupId == 2
                && restored.courses[2].availableSlots == std::vector<int>{2, 3},
            "重新读取后字段内容不正确");
    const auto result = timetable::solve(restored);
    require(result.found && timetable::checkSchedule(restored, result.placements).empty(),
            "重新读取后无法生成有效课表");

    const fs::path exported = temp / "schedule.tsv";
    timetable::exportSchedule(exported, restored, result.placements);
    const std::string exportedContents = readText(exported);
    for (const auto& course : restored.courses) {
        require(exportedContents.find(course.name) != std::string::npos,
                "导出的课表遗漏课程 " + course.name);
    }
    requireThrows([&] { timetable::exportSchedule(exported, restored, {}); },
                  "导出函数接受了不完整课表");
    require(readText(exported) == exportedContents, "失败的导出覆盖了已有文件");

    Data invalid = restored;
    invalid.courses.push_back(invalid.courses.front());
    requireThrows([&] { timetable::saveData(saved, invalid); }, "保存函数接受了重复课程编号");
    require(readText(saved) == savedContents, "失败的保存覆盖了已有文件");
    requireThrows([&] { timetable::saveData(temp / "missing" / "data.tsv", restored); },
                  "保存函数应报告不可写入的路径");
    requireThrows([&] { timetable::loadData(temp / "missing.tsv"); }, "应报告文件不存在");

    const fs::path malformed = temp / "malformed.tsv";
    writeText(malformed, "TIMETABLE\t99\n");
    requireThrows([&] { timetable::loadData(malformed); }, "接受了未知文件版本");
    writeText(malformed, "TIMETABLE\t1\nslot\t1\t第一节\nteacher\t1\t教师甲\t1,\n");
    requireThrows([&] { timetable::loadData(malformed); }, "接受了带空项的时段列表");
    writeText(malformed, "TIMETABLE\t1\nteacher\t1\t教师甲\t99\n");
    requireThrows([&] { timetable::loadData(malformed); }, "接受了不存在的时段编号");
    writeText(malformed, "TIMETABLE\t1\nslot\t1\t第一节\nslot\t1\t第二节\n");
    requireThrows([&] { timetable::loadData(malformed); }, "接受了重复时段编号");

    writeText(malformed, "\xEF\xBB\xBF" "TIMETABLE\t1\r\n"
              "# 真实行号包括注释和空行\r\n"
              "course\t10\t课程丙\t99\t8\t42\r\n"
              "\r\n"
              "slot\t4\t第一节\r\n"
              "group\t8\t\t30\t*\r\n"
              "teacher\t1\t教师甲\t*\r\n"
              "slot\t4\t第二节\r\n");
    std::string diagnostics;
    try {
        timetable::loadData(malformed);
    } catch (const std::exception& error) {
        diagnostics = error.what();
    }
    require(diagnostics.find("第 8 行：时段 4的编号重复") != std::string::npos
                && diagnostics.find("第 6 行：班级 8的名称") != std::string::npos
                && diagnostics.find("第 3 行：课程 10引用了不存在的教师 99") != std::string::npos
                && diagnostics.find("第 3 行：课程 10引用了不存在的时段 42") != std::string::npos,
            "导入错误未指出数据文件中的真实行号");

    const fs::path longName = temp / (std::string(251, 'a') + ".tsv");
    std::ofstream marker(longName, std::ios::binary);
    // 先确认当前文件系统接受该文件名，再检查保存和导出是否能覆盖它。
    if (marker) {
        marker.close();
        timetable::saveData(longName, restored);
        require(readText(longName) == savedContents, "长文件名保存后的内容不正确");
        timetable::exportSchedule(longName, restored, result.placements);
        require(readText(longName) == exportedContents, "长文件名导出后的内容不正确");
    }
    require(std::none_of(fs::directory_iterator(temp), fs::directory_iterator{},
                         [](const auto& item) { return item.is_directory(); }),
            "保存或导出留下了临时目录");
    std::cout << "[通过] 保存、重新读取、导出、非法数据和文件错误\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    const fs::path fixtureDirectory = argc > 1 ? argv[1] : "data";
    try {
        const TemporaryDirectory temp;
        testFixtures(fixtureDirectory);
        testSolverAgainstExhaustiveSearch();
        testRoomTimeMatching();
        testTimeDeficit();
        testIndependentChecker();
        testStorage(fixtureDirectory, temp.path);
        std::cout << "全部测试通过。\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "测试失败：" << error.what() << '\n';
        return 1;
    }
}
