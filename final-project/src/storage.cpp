#include "storage.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <tuple>

namespace timetable {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view fileHeader = "TIMETABLE\t1";
constexpr std::string_view utf8Bom = "\xEF\xBB\xBF";

void removeCarriageReturn(std::string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (std::size_t end = text.find(delimiter); end != std::string_view::npos;
         end = text.find(delimiter, start)) {
        fields.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    fields.push_back(text.substr(start));
    return fields;
}

std::string lineMessage(std::size_t lineNumber, const std::string& detail) {
    return "第 " + std::to_string(lineNumber) + " 行：" + detail;
}

std::runtime_error lineError(std::size_t lineNumber, const std::string& detail) {
    return std::runtime_error(lineMessage(lineNumber, detail));
}

void requireFieldCount(const std::vector<std::string_view>& fields,
                       std::size_t count, std::size_t lineNumber) {
    if (fields.size() != count) {
        throw lineError(lineNumber, "字段数量错误，请用制表符分隔字段。");
    }
}

int parsePositiveInt(std::string_view field, const std::string& label,
                     std::size_t lineNumber) {
    int value = 0;
    const char* end = field.data() + field.size();
    const auto result = std::from_chars(field.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value <= 0) {
        throw lineError(lineNumber, label + "必须是正整数。");
    }
    return value;
}

std::vector<int> parseSlots(std::string_view field, std::size_t lineNumber) {
    std::vector<int> slots;
    if (field != "*") {
        for (std::string_view id : split(field, ',')) {
            slots.push_back(parsePositiveInt(id, "可用时段编号", lineNumber));
        }
    }
    return slots;
}

RecordKind parseRecord(Data& data, std::string_view line, std::size_t lineNumber) {
    const auto fields = split(line, '\t');
    const auto type = fields.front();
    if (type == "slot") {
        requireFieldCount(fields, 3, lineNumber);
        data.slots.push_back({
            parsePositiveInt(fields[1], "时段编号", lineNumber), std::string(fields[2])
        });
        return RecordKind::Slot;
    }
    if (type == "teacher") {
        requireFieldCount(fields, 4, lineNumber);
        data.teachers.push_back({
            parsePositiveInt(fields[1], "教师编号", lineNumber), std::string(fields[2]),
            parseSlots(fields[3], lineNumber)
        });
        return RecordKind::Teacher;
    }
    if (type == "group") {
        requireFieldCount(fields, 5, lineNumber);
        data.groups.push_back({
            parsePositiveInt(fields[1], "班级编号", lineNumber), std::string(fields[2]),
            parsePositiveInt(fields[3], "班级人数", lineNumber), parseSlots(fields[4], lineNumber)
        });
        return RecordKind::Group;
    }
    if (type == "room") {
        requireFieldCount(fields, 5, lineNumber);
        data.rooms.push_back({
            parsePositiveInt(fields[1], "教室编号", lineNumber), std::string(fields[2]),
            parsePositiveInt(fields[3], "教室容量", lineNumber), parseSlots(fields[4], lineNumber)
        });
        return RecordKind::Room;
    }
    if (type == "course") {
        requireFieldCount(fields, 6, lineNumber);
        data.courses.push_back({
            parsePositiveInt(fields[1], "课程编号", lineNumber), std::string(fields[2]),
            parsePositiveInt(fields[3], "教师编号", lineNumber),
            parsePositiveInt(fields[4], "班级编号", lineNumber), parseSlots(fields[5], lineNumber)
        });
        return RecordKind::Course;
    }
    throw lineError(lineNumber, "未知记录类型 " + std::string(type) + "。");
}

void requireValid(const std::vector<std::string>& errors, const std::string& lead) {
    if (!errors.empty()) {
        std::string message = lead;
        for (const auto& error : errors) {
            message += "\n  " + error;
        }
        throw std::runtime_error(message);
    }
}

std::string formatSlots(const std::vector<int>& slots) {
    if (slots.empty()) {
        return "*";
    }
    std::string formatted = std::to_string(slots.front());
    for (std::size_t i = 1; i < slots.size(); ++i) {
        formatted += "," + std::to_string(slots[i]);
    }
    return formatted;
}

fs::path createStagingDirectory(const fs::path& target) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        const fs::path directory = target.parent_path() / (".timetable-tmp-" + std::to_string(attempt));
        std::error_code error;
        if (fs::create_directory(directory, error)) {
            return directory;
        }
        if (error && error != std::errc::file_exists) {
            throw std::runtime_error("无法为文件创建临时目录 " + target.u8string() +
                                     "（" + error.message() + "）。");
        }
    }
    throw std::runtime_error("无法找到可用的临时目录 " + target.u8string() + "。");
}

// 写入临时文件，成功关闭后，再用一次更名替换目标文件。
template <typename Writer>
void writeFile(const fs::path& target, Writer writer) {
    if (target.filename().empty()) {
        throw std::runtime_error("请输入完整的文件名。");
    }

    const fs::path directory = createStagingDirectory(target);
    const fs::path temporary = directory / "content";
    std::error_code ignored;
    try {
        std::ofstream output(temporary, std::ios::binary);
        if (!output) {
            throw std::runtime_error("无法打开临时文件 " + temporary.u8string() + "。");
        }
        writer(output);
        output.close();
        if (!output) {
            throw std::runtime_error("无法写完文件 " + target.u8string() + "。");
        }

        std::error_code error;
        fs::rename(temporary, target, error);
        if (error) {
            throw std::runtime_error("无法替换文件 " + target.u8string() +
                                     "（" + error.message() + "）。");
        }
    } catch (...) {
        fs::remove(temporary, ignored);
        fs::remove(directory, ignored);
        throw;
    }
    fs::remove(directory, ignored);
}

// 课表已通过独立检查，查找时仍保留错误处理，避免无效引用。
template <typename Record>
const Record& findRecord(const std::vector<Record>& records, int id) {
    const auto found = std::find_if(records.begin(), records.end(),
                                    [id](const Record& record) { return record.id == id; });
    if (found == records.end()) {
        throw std::runtime_error("找不到课表引用的编号 " + std::to_string(id) + "。");
    }
    return *found;
}

}  // namespace

Data loadData(const fs::path& path) {
    std::error_code statusError;
    if (fs::is_directory(path, statusError)) {
        throw std::runtime_error("数据路径是目录，请指定数据文件 " + path.u8string() + "。");
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("无法打开数据文件 " + path.u8string() + "。");
    }
    std::string line;
    if (!std::getline(input, line) && input.bad()) {
        throw std::runtime_error("读取数据文件时发生错误 " + path.u8string() + "。");
    }
    removeCarriageReturn(line);
    if (line.compare(0, utf8Bom.size(), utf8Bom) == 0) {
        line.erase(0, utf8Bom.size());
    }
    if (line != fileHeader) {
        throw lineError(1, "数据文件头应为 TIMETABLE、制表符和版本号 1。");
    }

    Data data;
    std::map<RecordKind, std::vector<std::size_t>> sourceLines;
    std::size_t lineNumber = 1;
    while (std::getline(input, line)) {
        ++lineNumber;
        removeCarriageReturn(line);
        if (!line.empty() && line.front() != '#') {
            const RecordKind kind = parseRecord(data, line, lineNumber);
            sourceLines[kind].push_back(lineNumber);
        }
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("读取数据文件时发生错误 " + path.u8string() + "。");
    }
    std::vector<std::string> errors;
    for (const DataError& error : validateDataRecords(data)) {
        errors.push_back(lineMessage(sourceLines.at(error.kind).at(error.index), error.message));
    }
    requireValid(errors, "数据文件中有无效记录。");
    return data;
}

void saveData(const fs::path& path, const Data& data) {
    requireValid(validateData(data), "数据中有无效记录。");
    writeFile(path, [&data](std::ostream& output) {
        output << fileHeader << '\n';
        for (const auto& slot : data.slots) {
            output << "slot\t" << slot.id << '\t' << slot.name << '\n';
        }
        for (const auto& teacher : data.teachers) {
            output << "teacher\t" << teacher.id << '\t' << teacher.name << '\t'
                   << formatSlots(teacher.availableSlots) << '\n';
        }
        for (const auto& group : data.groups) {
            output << "group\t" << group.id << '\t' << group.name << '\t'
                   << group.size << '\t' << formatSlots(group.availableSlots) << '\n';
        }
        for (const auto& room : data.rooms) {
            output << "room\t" << room.id << '\t' << room.name << '\t'
                   << room.capacity << '\t' << formatSlots(room.availableSlots) << '\n';
        }
        for (const auto& course : data.courses) {
            output << "course\t" << course.id << '\t' << course.name << '\t' << course.teacherId << '\t'
                   << course.groupId << '\t' << formatSlots(course.availableSlots) << '\n';
        }
    });
}

void exportSchedule(const fs::path& path, const Data& data,
                    const std::vector<Placement>& placements) {
    requireValid(checkSchedule(data, placements), "课表有错误，无法导出。");
    auto ordered = placements;
    std::sort(ordered.begin(), ordered.end(), [](const Placement& lhs, const Placement& rhs) {
        return std::tie(lhs.slotId, lhs.roomId, lhs.courseId) <
               std::tie(rhs.slotId, rhs.roomId, rhs.courseId);
    });
    writeFile(path, [&data, &ordered](std::ostream& output) {
        output << "时段编号\t时段\t教室编号\t教室\t课程编号\t课程\t教师\t班级\t人数\t容量\n";
        for (const auto& placement : ordered) {
            const auto& slot = findRecord(data.slots, placement.slotId);
            const auto& room = findRecord(data.rooms, placement.roomId);
            const auto& course = findRecord(data.courses, placement.courseId);
            const auto& teacher = findRecord(data.teachers, course.teacherId);
            const auto& group = findRecord(data.groups, course.groupId);
            output << slot.id << '\t' << slot.name << '\t' << room.id << '\t' << room.name << '\t'
                   << course.id << '\t' << course.name << '\t' << teacher.name << '\t' << group.name
                   << '\t' << group.size << '\t' << room.capacity << '\n';
        }
    });
}

}  // namespace timetable
