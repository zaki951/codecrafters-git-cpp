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




/**
 * @enum KindOfCmd
 * @brief Kind of command in a Git ref-delta stream: copy from base or add literal bytes.
 */
enum class KindOfCmd {
    Copy,
    Add
};

/**
 * @brief Determine the command kind from the opcode byte.
 * @param byte Opcode byte where high bit indicates copy (1) or add (0).
 * @return KindOfCmd
 */
KindOfCmd get_kind_from_byte(uint8_t byte) {
    return byte & 0x80 ? KindOfCmd::Copy : KindOfCmd::Add;
}




/**
 * @class RefDelta
 * @brief Applies a delta (ref-delta) to a base object and writes the reconstructed object.
 */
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
        uint32_t ref_content_index = 0;
        std::ifstream file(std::string(file_src),  std::ios::binary);
        std::vector<char> cbase((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        const std::string sbase_full = *FileReader::decompress_git_object(cbase);
        auto nul = sbase_full.find('\0');

        std::string_view sbase(
            sbase_full.data() + nul + 1,
            sbase_full.size() - nul - 1
        );
        
        std::vector<char> out; 
        out.reserve(dst_size);
        
        std::cout << "[START] sbase.size()=" << sbase.size() << " dst_size=" << dst_size 
                  << " ref_content.size()=" << ref_content.size() << std::endl;

        while (out.size() < dst_size) {
            uint8_t opcode = ref_content[ref_content_index++];
            auto cmd = get_kind_from_byte(opcode);
            switch (cmd) {
            case KindOfCmd::Add:
            {
                uint32_t size = opcode & 0x7F;
                std::cout << "[ADD] opcode=0x" << std::hex << (int)opcode << std::dec 
                          << " size=" << size << " out.size()=" << out.size() 
                          << " ref_content_index=" << ref_content_index << std::endl;
                
                if (size == 0) {
                    std::cout << "[ERROR] ADD size is 0 - need to handle multi-byte size!" << std::endl;
                }
                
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
                std::cout << "[COPY START] opcode=0x" << std::hex << (int)opcode << std::dec 
                          << " ref_content_index=" << ref_content_index << std::endl;

                uint32_t offset = 0;
                uint32_t size   = 0;

                if (opcode & 0x01) { offset |= (uint8_t)ref_content[ref_content_index]; std::cout << "  offset byte 0: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }
                if (opcode & 0x02) { offset |= (uint8_t)ref_content[ref_content_index] << 8; std::cout << "  offset byte 1: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }
                if (opcode & 0x04) { offset |= (uint8_t)ref_content[ref_content_index] << 16; std::cout << "  offset byte 2: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }
                if (opcode & 0x08) { offset |= (uint8_t)ref_content[ref_content_index] << 24; std::cout << "  offset byte 3: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }

                if (opcode & 0x10) { size |= (uint8_t)ref_content[ref_content_index]; std::cout << "  size byte 0: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }
                if (opcode & 0x20) { size |= (uint8_t)ref_content[ref_content_index] << 8; std::cout << "  size byte 1: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }
                if (opcode & 0x40) { size |= (uint8_t)ref_content[ref_content_index] << 16; std::cout << "  size byte 2: 0x" << std::hex << (int)ref_content[ref_content_index] << std::dec << std::endl; ref_content_index++; }

                if (size == 0)
                        size = 0x10000;

                std::cout << "[COPY] offset=" << offset << " size=" << size 
                          << " sbase.size()=" << sbase.size() << " out.size()=" << out.size() << std::endl;

                if (offset + size > sbase.size()) {
                    std::cout << "[ERROR COPY] offset+size=" << (offset+size) << " > sbase.size()=" << sbase.size() << std::endl;
                }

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
        auto sha = FileWriter(dir).write_file(get_object_type(sbase_full), std::string_view(out.data(), out.size()));
        std::cout << sha.value() << std::endl;
    }

    /**
     * @brief Extract the object type string (e.g., "blob ") from a decompressed object.
     * @param sbase_full Full decompressed object including header and payload.
     * @return Object type string with trailing space, suitable to be used as prefix.
     */
    std::string get_object_type(const std::string& sbase_full) {
        auto nul_pos = sbase_full.find('\0');
        std::string type_line = sbase_full.substr(0, nul_pos);
        auto space_pos = type_line.find(' ');
        return type_line.substr(0, space_pos) + " ";
    }
private:
    std::string_view file_src;
    size_t src_size;
    size_t dst_size;
};