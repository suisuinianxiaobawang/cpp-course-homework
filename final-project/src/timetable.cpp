#include "timetable.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace timetable {
namespace {

std::string recordLabel(const std::string& kind, int id) {
    return kind + " " + std::to_string(id);
}

struct RecordValidation {
    RecordKind kind;
    std::size_t index;
    std::string label;
    std::vector<DataError>& errors;

    void add(const std::string& detail) const {
        errors.push_back({kind, index, label + detail});
    }
};

template <typename Record>
std::set<int> validateRecords(const std::vector<Record>& records, RecordKind kind,
                              const std::string& name, std::vector<DataError>& errors) {
    std::set<int> ids;
    for (std::size_t index = 0; index < records.size(); ++index) {
        const Record& record = records[index];
        const RecordValidation validation{kind, index, recordLabel(name, record.id), errors};
        if (record.id <= 0) {
            validation.add("的编号必须为正整数。");
        }
        if (!ids.insert(record.id).second) {
            validation.add("的编号重复。");
        }
        const bool hasControl = std::any_of(record.name.begin(), record.name.end(), [](unsigned char ch) {
            return ch < 32 || ch == 127;
        });
        if (record.name.find_first_not_of(' ') == std::string::npos || hasControl) {
            validation.add("的名称不能为空白或含有控制字符。");
        }
    }
    return ids;
}

void validateAvailableSlots(const std::vector<int>& availableSlots, const std::set<int>& slotIds,
                            const RecordValidation& validation) {
    std::set<int> seen;
    for (int slotId : availableSlots) {
        if (slotIds.count(slotId) == 0) {
            validation.add("引用了不存在的时段 " + std::to_string(slotId) + "。");
        }
        if (!seen.insert(slotId).second) {
            validation.add("重复填写了可用时段 " + std::to_string(slotId) + "。");
        }
    }
}

template <typename Record>
const Record* findRecord(const std::vector<Record>& records, int id) {
    const auto found = std::find_if(records.begin(), records.end(), [id](const Record& record) {
        return record.id == id;
    });
    return found == records.end() ? nullptr : &*found;
}

bool allowsSlot(const std::vector<int>& availableSlots, int slotId) {
    return availableSlots.empty() ||
           std::find(availableSlots.begin(), availableSlots.end(), slotId) != availableSlots.end();
}

std::string courseLabel(const Course& course) {
    return recordLabel("课程", course.id) + "（" + course.name + "）";
}

using Bookings = std::map<std::pair<int, int>, const Course*>;

void checkBooking(Bookings& bookings, const Slot& slot, int resourceId,
                  const std::string& resourceName, const char* kind, const Course& course,
                  std::vector<std::string>& errors) {
    const auto [booking, inserted] = bookings.emplace(std::make_pair(slot.id, resourceId), &course);
    if (!inserted && booking->second->id != course.id) {
        errors.push_back(std::string(kind) + "冲突，" + courseLabel(*booking->second) + "与" +
                         courseLabel(course) + "在" + slot.name + "同时占用" + resourceName + "。");
    }
}

struct PlacementOption {
    Placement placement;
    std::size_t slotIndex;
};

struct CourseOptions {
    int teacherId;
    int groupId;
    std::vector<PlacementOption> placements;
};

struct SlotBookings {
    std::set<int> teachers;
    std::set<int> groups;
    std::set<int> rooms;
};

std::vector<CourseOptions> collectOptions(const Data& data) {
    std::vector<CourseOptions> courses;
    for (const Course& course : data.courses) {
        const Teacher& teacher = *findRecord(data.teachers, course.teacherId);
        const StudentGroup& group = *findRecord(data.groups, course.groupId);
        CourseOptions options{teacher.id, group.id, {}};
        for (std::size_t slotIndex = 0; slotIndex < data.slots.size(); ++slotIndex) {
            const Slot& slot = data.slots[slotIndex];
            if (!allowsSlot(course.availableSlots, slot.id) ||
                !allowsSlot(teacher.availableSlots, slot.id) || !allowsSlot(group.availableSlots, slot.id)) {
                continue;
            }
            for (const Room& room : data.rooms) {
                if (room.capacity >= group.size && allowsSlot(room.availableSlots, slot.id)) {
                    options.placements.push_back({{course.id, slot.id, room.id}, slotIndex});
                }
            }
        }
        courses.push_back(std::move(options));
    }
    return courses;
}

// 同一教师或班级在每个时段最多上一门课。
struct SlotDemand {
    std::size_t courses = 0;
    std::set<std::size_t> slots;
};

bool enoughTime(const std::vector<CourseOptions>& courses) {
    std::map<int, SlotDemand> teachers, groups;
    for (const CourseOptions& course : courses) {
        auto& teacher = teachers[course.teacherId];
        auto& group = groups[course.groupId];
        ++teacher.courses;
        ++group.courses;
        for (const auto& option : course.placements) {
            teacher.slots.insert(option.slotIndex);
            group.slots.insert(option.slotIndex);
        }
    }
    const auto overloaded = [](const auto& item) {
        return item.second.courses > item.second.slots.size();
    };
    return std::none_of(teachers.begin(), teachers.end(), overloaded) &&
           std::none_of(groups.begin(), groups.end(), overloaded);
}

using RoomTime = std::pair<std::size_t, int>;

// 在课程与教室时段之间找增广路，让占用该位置的课程尝试其他位置。
bool matchRoom(std::size_t index, const std::vector<CourseOptions>& courses,
               std::map<RoomTime, std::size_t>& owner, std::set<RoomTime>& visited) {
    for (const auto& option : courses[index].placements) {
        const RoomTime key{option.slotIndex, option.placement.roomId};
        if (!visited.insert(key).second) {
            continue;
        }
        const auto current = owner.find(key);
        if (current == owner.end() || matchRoom(current->second, courses, owner, visited)) {
            owner[key] = index;
            return true;
        }
    }
    return false;
}

bool enoughRoomTimes(const std::vector<CourseOptions>& courses) {
    std::map<RoomTime, std::size_t> owner;
    for (std::size_t index = 0; index < courses.size(); ++index) {
        std::set<RoomTime> visited;
        // 通常能直接取一个空位，只有空位都被占用才需要调整已有匹配。
        const auto& options = courses[index].placements;
        const auto free = std::find_if(options.begin(), options.end(), [&](const auto& option) {
            return owner.count({option.slotIndex, option.placement.roomId}) == 0;
        });
        if (free != options.end()) {
            owner[{free->slotIndex, free->placement.roomId}] = index;
            continue;
        }
        if (!matchRoom(index, courses, owner, visited)) {
            return false;
        }
    }
    return true;
}

bool canPlace(const CourseOptions& course, const PlacementOption& option, const SlotBookings& bookings) {
    return bookings.teachers.count(course.teacherId) == 0 &&
           bookings.groups.count(course.groupId) == 0 && bookings.rooms.count(option.placement.roomId) == 0;
}

bool search(const std::vector<CourseOptions>& courses, std::vector<bool>& assigned,
            std::vector<SlotBookings>& bookings, SolveResult& result) {
    ++result.nodes;
    if (result.placements.size() == courses.size()) {
        return true;
    }

    // 每层重新数剩余选项。发现任一课程无处可排时，立即撤销上一层的选择。
    std::size_t nextCourse = courses.size();
    std::size_t fewestOptions = 0;
    for (std::size_t i = 0; i < courses.size(); ++i) {
        if (assigned[i]) {
            continue;
        }
        const CourseOptions& course = courses[i];
        const auto available = std::count_if(course.placements.begin(), course.placements.end(),
                                             [&](const PlacementOption& option) {
                                                 return canPlace(course, option, bookings[option.slotIndex]);
                                             });
        const auto optionCount = static_cast<std::size_t>(available);
        if (optionCount == 0) {
            return false;
        }
        if (nextCourse == courses.size() || optionCount < fewestOptions) {
            nextCourse = i;
            fewestOptions = optionCount;
        }
    }

    const CourseOptions& course = courses[nextCourse];
    assigned[nextCourse] = true;
    for (const PlacementOption& option : course.placements) {
        SlotBookings& slot = bookings[option.slotIndex];
        if (!canPlace(course, option, slot)) {
            continue;
        }
        const int roomId = option.placement.roomId;
        slot.teachers.insert(course.teacherId);
        slot.groups.insert(course.groupId);
        slot.rooms.insert(roomId);
        result.placements.push_back(option.placement);
        if (search(courses, assigned, bookings, result)) {
            return true;
        }
        result.placements.pop_back();
        slot.teachers.erase(course.teacherId);
        slot.groups.erase(course.groupId);
        slot.rooms.erase(roomId);
    }
    assigned[nextCourse] = false;
    return false;
}

}  // namespace

std::vector<DataError> validateDataRecords(const Data& data) {
    std::vector<DataError> errors;
    const auto slotIds = validateRecords(data.slots, RecordKind::Slot, "时段", errors);
    const auto teacherIds = validateRecords(data.teachers, RecordKind::Teacher, "教师", errors);
    const auto groupIds = validateRecords(data.groups, RecordKind::Group, "班级", errors);
    validateRecords(data.rooms, RecordKind::Room, "教室", errors);
    validateRecords(data.courses, RecordKind::Course, "课程", errors);

    for (std::size_t index = 0; index < data.teachers.size(); ++index) {
        const Teacher& teacher = data.teachers[index];
        const RecordValidation validation{RecordKind::Teacher, index, recordLabel("教师", teacher.id), errors};
        validateAvailableSlots(teacher.availableSlots, slotIds, validation);
    }
    for (std::size_t index = 0; index < data.groups.size(); ++index) {
        const StudentGroup& group = data.groups[index];
        const RecordValidation validation{RecordKind::Group, index, recordLabel("班级", group.id), errors};
        if (group.size <= 0) {
            validation.add("的人数必须为正整数。");
        }
        validateAvailableSlots(group.availableSlots, slotIds, validation);
    }
    for (std::size_t index = 0; index < data.rooms.size(); ++index) {
        const Room& room = data.rooms[index];
        const RecordValidation validation{RecordKind::Room, index, recordLabel("教室", room.id), errors};
        if (room.capacity <= 0) {
            validation.add("的容量必须为正整数。");
        }
        validateAvailableSlots(room.availableSlots, slotIds, validation);
    }
    for (std::size_t index = 0; index < data.courses.size(); ++index) {
        const Course& course = data.courses[index];
        const RecordValidation validation{RecordKind::Course, index, recordLabel("课程", course.id), errors};
        if (teacherIds.count(course.teacherId) == 0) {
            validation.add("引用了不存在的教师 " + std::to_string(course.teacherId) + "。");
        }
        if (groupIds.count(course.groupId) == 0) {
            validation.add("引用了不存在的班级 " + std::to_string(course.groupId) + "。");
        }
        validateAvailableSlots(course.availableSlots, slotIds, validation);
    }
    return errors;
}

std::vector<std::string> validateData(const Data& data) {
    auto issues = validateDataRecords(data);
    std::vector<std::string> messages;
    messages.reserve(issues.size());
    for (DataError& issue : issues) {
        messages.push_back(std::move(issue.message));
    }
    return messages;
}

SolveResult solve(const Data& data) {
    const auto errors = validateData(data);
    if (!errors.empty()) {
        throw std::invalid_argument(errors.front());
    }
    const auto courses = collectOptions(data);
    if (!enoughTime(courses) || !enoughRoomTimes(courses)) {
        return {false, {}, 0};
    }
    std::vector<bool> assigned(courses.size(), false);
    std::vector<SlotBookings> bookings(data.slots.size());
    SolveResult result{false, {}, 0};
    result.placements.reserve(courses.size());
    result.found = search(courses, assigned, bookings, result);
    return result;
}

std::vector<std::string> checkSchedule(const Data& data, const std::vector<Placement>& placements) {
    auto errors = validateData(data);
    if (!errors.empty()) {
        return errors;
    }

    std::set<int> placedCourses;
    Bookings teacherBookings;
    Bookings groupBookings;
    Bookings roomBookings;
    for (const Placement& placement : placements) {
        const Course* course = findRecord(data.courses, placement.courseId);
        if (course == nullptr) {
            errors.push_back(recordLabel("课程", placement.courseId) + "不存在。");
            continue;
        }
        const std::string label = courseLabel(*course);
        if (!placedCourses.insert(course->id).second) {
            errors.push_back(label + "被安排了多次。");
        }
        const Slot* slot = findRecord(data.slots, placement.slotId);
        const Room* room = findRecord(data.rooms, placement.roomId);
        if (slot == nullptr) {
            errors.push_back(label + "安排在不存在的时段 " + std::to_string(placement.slotId) + "。");
        }
        if (room == nullptr) {
            errors.push_back(label + "安排在不存在的教室 " + std::to_string(placement.roomId) + "。");
        }

        const Teacher& teacher = *findRecord(data.teachers, course->teacherId);
        const StudentGroup& group = *findRecord(data.groups, course->groupId);
        if (room != nullptr && room->capacity < group.size) {
            errors.push_back(label + "的教室容量不足，" + group.name + "有 " +
                             std::to_string(group.size) + " 人，" + room->name + "只能容纳 " +
                             std::to_string(room->capacity) + " 人。");
        }
        if (slot == nullptr) {
            continue;
        }
        if (!allowsSlot(course->availableSlots, slot->id)) {
            errors.push_back(label + "在" + slot->name + "不可安排。");
        }
        if (!allowsSlot(teacher.availableSlots, slot->id)) {
            errors.push_back(label + "的教师" + teacher.name + "在" + slot->name + "不可用。");
        }
        if (!allowsSlot(group.availableSlots, slot->id)) {
            errors.push_back(label + "的班级" + group.name + "在" + slot->name + "不可用。");
        }
        checkBooking(teacherBookings, *slot, teacher.id, teacher.name, "教师", *course, errors);
        checkBooking(groupBookings, *slot, group.id, group.name, "班级", *course, errors);
        if (room != nullptr) {
            if (!allowsSlot(room->availableSlots, slot->id)) {
                errors.push_back(label + "的教室" + room->name + "在" + slot->name + "不可用。");
            }
            checkBooking(roomBookings, *slot, room->id, room->name, "教室", *course, errors);
        }
    }
    for (const Course& course : data.courses) {
        if (placedCourses.count(course.id) == 0) {
            errors.push_back(courseLabel(course) + "尚未安排。");
        }
    }
    return errors;
}

}  // namespace timetable
