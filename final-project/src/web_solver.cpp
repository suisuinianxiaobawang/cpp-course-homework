#include "storage.hpp"
#include "timetable.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

// 网页服务为每次请求提供独立的输入、标准化数据和课表文件。
int main(int argc, char* argv[]) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--check") {
            const auto data = timetable::loadData(argv[2]);
            std::vector<timetable::Placement> trial;
            timetable::Placement row{};
            while (std::cin >> std::ws && !std::cin.eof()) {
                if (!(std::cin >> row.courseId >> row.slotId >> row.roomId)) {
                    throw std::invalid_argument("试调记录需要三个整数编号。");
                }
                trial.push_back(row);
            }
            for (const auto& error : timetable::checkSchedule(data, trial)) {
                std::cout << error << '\n';
            }
            return 0;
        }
        if (argc != 4) {
            throw std::invalid_argument("需要输入资料、输出资料和输出课表三个路径。");
        }
        const auto data = timetable::loadData(argv[1]);
        timetable::saveData(argv[2], data);
        const auto result = timetable::solve(data);
        if (result.found) {
            timetable::exportSchedule(argv[3], data, result.placements);
        }
        std::cout << result.nodes << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
