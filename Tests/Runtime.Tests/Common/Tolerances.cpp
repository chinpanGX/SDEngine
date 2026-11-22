#include "Common/Tolerances.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

namespace SDEngine::Tests
{
    double GetTolerance(std::string_view name)
    {
        static const nlohmann::json tolerances = []
        {
            std::ifstream stream(std::filesystem::path(SDENGINE_TESTS_DIR) / "tolerances.json", std::ios::binary);
            if (!stream)
            {
                throw std::runtime_error("Tests/tolerances.json を開けない");
            }
            return nlohmann::json::parse(stream);
        }();
        const auto found = tolerances.find(name);
        if (found == tolerances.end())
        {
            throw std::out_of_range("許容値が tolerances.json に無い: " + std::string(name));
        }
        return found->at("value").get<double>();
    }
}
