#pragma once


#include <exception>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <zlib.h>
#include <iostream>
#include <array>
#include <expected>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include "file.h"




enum class KindOfCmd {
    Copy,
    Add
};

KindOfCmd get_kind_from_byte(uint8_t byte) {
    return byte & 80 ? KindOfCmd::Copy : KindOfCmd::Add;
}




class RefDelta {
public:
    RefDelta(std::string_view dir, 
            std::string_view file_src, 
            std::string_view ref_content,
            size_t src_size,
            size_t dst_size) : 
                file_src(file_src),
                src_size(src_size),
                dst_size(dst_size) {
        DBG("file src {}\n content {}", file_src, ref_content);
        uint32_t ref_content_index = 0;
        std::ifstream file(std::string(file_src),  std::ios::binary);
        std::vector<char> cbase((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        const std::string sbase = *FileReader::decompress_git_object(cbase);
        
        std::string type;
        for (auto c : sbase) {
            type += c;
        }
        std::cout << type << std::endl;
        std::vector<char> out; 
        out.reserve(dst_size);
        while (out.size() < dst_size) {
            uint8_t opcode = ref_content[ref_content_index++];
            auto cmd = get_kind_from_byte(opcode);
            switch (cmd) {
            case KindOfCmd::Add:
            {
                uint32_t size = opcode & 0x7F;
                assert(size > 0);
                assert(ref_content_index + size <= ref_content.size());
                assert(out.size() + size <= dst_size);
                out.insert(
                    out.end(),
                    ref_content.begin() + ref_content_index,
                    ref_content.begin() + ref_content_index + size
                );
                ref_content_index += size;
                break;
            }
            case KindOfCmd::Copy:
            {
                uint32_t offset = 0;
                uint32_t size   = 0;

                if (opcode & 0x01) offset |= (uint8_t)ref_content[ref_content_index++];
                if (opcode & 0x02) offset |= (uint8_t)ref_content[ref_content_index++] << 8;
                if (opcode & 0x04) offset |= (uint8_t)ref_content[ref_content_index++] << 16;
                if (opcode & 0x08) offset |= (uint8_t)ref_content[ref_content_index++] << 24;

                if (opcode & 0x10) size |= (uint8_t)ref_content[ref_content_index++];
                if (opcode & 0x20) size |= (uint8_t)ref_content[ref_content_index++] << 8;
                if (opcode & 0x40) size |= (uint8_t)ref_content[ref_content_index++] << 16;

                if (size == 0)
                    size = 0x10000;

                assert(offset + size <= sbase.size());

                out.insert(
                    out.end(),
                    sbase.begin() + offset,
                    sbase.begin() + offset + size
                );
                break;
            }
            }
        }
        auto sha = FileWriter(dir).write_file("blob ", std::string_view(out.data(), out.size()));
        std::cout << *sha << std::endl;
        // std::cout << "print status: "<< FileReader::print(compressed, "")  << std::endl;
    } 

private:
    std::string_view file_src;
    size_t src_size;
    size_t dst_size;
};