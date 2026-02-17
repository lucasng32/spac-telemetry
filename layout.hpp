#pragma once
#include <vector>
#include <string>
#include <cstdint>

// forward declaration of SPAC
namespace SPAC
{
    void register_field_internally(const std::string &name, int width, int offset, std::string type);
}

namespace NB
{
    struct Field
    {
        std::string name;
        int width;
        int offset;
        std::string type_name;
    };

    struct Layout
    {
        std::vector<Field> fields;
        int current_offset = 0;

        template <typename T>
        Field add_field(std::string name, int custom_width = 0)
        {
            int w;
            if (custom_width > 0)
            {
                w = custom_width;
            }
            else
            {
                w = sizeof(T) * 8; // Default to standard type size (e.g., 8 for uint8_t)
            }

            std::string t_name = "ap_uint<" + std::to_string(w) + ">";

            Field f = {name, w, current_offset, t_name};
            fields.push_back(f);
            SPAC::register_field_internally(name, w, current_offset, t_name);

            current_offset += w;
            return f;
        }
    };
}