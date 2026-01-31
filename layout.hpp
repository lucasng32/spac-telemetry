#include <vector>
#include <string>
#include <cstdint>

namespace NB {
    struct Field {
        std::string name;
        int width;
        int offset;
        std::string type_name;
    };

    struct Layout {
        std::vector<Field> fields;
        int current_offset = 0;

        template <typename T>
        Field add_field(std::string name) {
            int w = sizeof(T) * 8; 
            std::string t_name = "ap_uint<" + std::to_string(w) + ">";
            Field f = {name, w, current_offset, t_name};
            fields.push_back(f);
            current_offset += w;
            return f;
        }
    };
}