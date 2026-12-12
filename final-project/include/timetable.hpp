#ifndef TIMETABLE_HPP
#define TIMETABLE_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace timetable {

struct Slot {
    int id;
    std::string name;
};

struct Teacher {
    int id;
    std::string name;
    std::vector<int> availableSlots;
};

struct StudentGroup {
    int id;
    std::string name;
    int size;
    std::vector<int> availableSlots;
};

struct Room {
    int id;
    std::string name;
    int capacity;
    std::vector<int> availableSlots;
};

struct Course {
    int id;
    std::string name;
    int teacherId;
    int groupId;
    std::vector<int> availableSlots;
};

struct Data {
    std::vector<Slot> slots;
    std::vector<Teacher> teachers;
    std::vector<StudentGroup> groups;
    std::vector<Room> rooms;
    std::vector<Course> courses;
};

struct Placement {
    int courseId;
    int slotId;
    int roomId;
};

struct SolveResult {
    bool found;
    std::vector<Placement> placements;
    // 递归调用次数，预检判定无解时为 0，否则包括初始空课表和找到的完整课表。
    std::size_t nodes;
};

enum class RecordKind { Slot, Teacher, Group, Room, Course };

struct DataError {
    RecordKind kind;
    std::size_t index;  // 对应记录在该类型容器中的下标。
    std::string message;
};

// 各记录的 availableSlots 为空时，表示该记录适用于全部已定义时段。
std::vector<DataError> validateDataRecords(const Data& data);
std::vector<std::string> validateData(const Data& data);
SolveResult solve(const Data& data);
std::vector<std::string> checkSchedule(const Data& data, const std::vector<Placement>& placements);

}  // namespace timetable

#endif
