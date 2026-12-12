#ifndef TIMETABLE_STORAGE_HPP
#define TIMETABLE_STORAGE_HPP

#include "timetable.hpp"

#include <filesystem>

namespace timetable {

// 文件格式、数据或读写出错时抛出 std::runtime_error。
Data loadData(const std::filesystem::path& path);
void saveData(const std::filesystem::path& path, const Data& data);
void exportSchedule(const std::filesystem::path& path, const Data& data,
                    const std::vector<Placement>& placements);

}  // namespace timetable

#endif
