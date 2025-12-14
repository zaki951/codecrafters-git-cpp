

// Tree 

#include <exception>
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <iostream>
#include <vector>
#include <expected>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include <cstring>

enum class FileMode : uint32_t {
    RegularFile = 0100644,
    Executable = 0100755,
    Symlink = 0120000,
    Directory = 040000

};

std::optional<FileMode> get_filemode(std::string_view s)
{
    uint32_t out = 0;

    auto [ptr, ec] = std::from_chars(
        s.data(),
        s.data() + s.size(),
        out,
        8 // octal
    );

    if (ec != std::errc{} || ptr != s.data() + s.size())
        return std::nullopt;
        
    switch (static_cast<FileMode>(out))
    {
    case FileMode::RegularFile:
    case FileMode::Executable:
    case FileMode::Symlink:
    case FileMode::Directory:
        return static_cast<FileMode>(out);
    default:
        return std::nullopt;
    }
}


struct TreeElement {
    FileMode mode;
    std::string name;
    std::array<std::byte, 20> sha;

    static std::expected<std::vector<TreeElement>, int> from(std::string_view s) {
        std::vector<TreeElement> out;
        std::size_t i = 0;

        while (i < s.size())
        {
            auto space = s.find(' ', i);
            if (space == std::string_view::npos)
                return std::unexpected(EXIT_FAILURE);
            
            auto mode_sv = s.substr(i, space - i);
            auto mode = get_filemode(mode_sv);
            if (!mode)
                return std::unexpected(EXIT_FAILURE);

            auto nul = s.find('\0', space + 1);
            if (nul == std::string_view::npos)
                return std::unexpected(EXIT_FAILURE);

            auto name = s.substr(space + 1, nul - (space + 1));

            if (nul + 1 + 20 > s.size())
                return std::unexpected(EXIT_FAILURE);

            std::array<std::byte, 20> sha;
            std::memcpy(sha.data(), s.data() + nul + 1, 20);

            out.push_back(TreeElement{
                *mode,
                std::string(name),
                sha
            });

            i = nul + 1 + 20;
        }

        return out;
    }
};

class TreeObject {
public :
    TreeObject(std::string_view hash) : file (get_file_from_hash(hash).c_str(), std::ios::binary) {    
        if (!file) {
            throw FileErr(FileErr::FILE_NOT_FOUND);
        }
    }

    std::string get_file_from_hash(std::string_view hash) const {
        if (hash.size() < 3) {
            return "";
        } else {
            return std::string(GIT_OBJECT_PREFIX) +
                std::string(hash.substr(0, 2)) +
                "/" +
                std::string(hash.substr(2));
        }
    }


    std::expected<std::string, GitObjectError> decompress_git_object() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    
        constexpr size_t BUFF_SIZE = 4096;
        z_stream strm {0};
        strm.next_in = reinterpret_cast<Bytef*>(compressed.data());
        strm.avail_in = compressed.size();

        // inflateInit2 avec 15+32 permet de gérer gzip/zlib
        if (inflateInit2(&strm, 15 + 32) != Z_OK)
            return std::unexpected(GitObjectError::InflateInit);

        std::string decompressed;
        std::vector<char> buffer(BUFF_SIZE);
        int ret;

        do {
            strm.next_out = reinterpret_cast<Bytef*>(buffer.data());
            strm.avail_out = buffer.size();
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END)
                return std::unexpected(GitObjectError::Parse);

            decompressed.append(buffer.data(), buffer.size() - strm.avail_out);
        } while (ret != Z_STREAM_END);

        inflateEnd(&strm);
        return decompressed;
    }

    std::expected<std::string_view, GitObjectError> remove_tree_prefix(std::string_view s) {
        constexpr std::string_view prefix = "tree ";
        if (s.starts_with(prefix)) {
            int i = prefix.size();
            for (; i < s.size() && std::isdigit(s[i]); ++i) {}

            if (i == s.size() 
                || i == prefix.size()
                || s[i++] != 0) {
                return std::unexpected(GitObjectError::Parse);
            }
            return s.substr(i);
        }
        return std::unexpected(GitObjectError::Parse);
    }
    

    int print() {
        if (auto value = decompress_git_object(); value.has_value()) {
            if (auto finals = remove_tree_prefix(*value); finals.has_value()) {
                if (auto tree = TreeElement::from(*finals); tree.has_value()) {
                    for (auto& el : *tree) {
                        std::println("{}", el.name);
                    }
                } else {
                    std::cerr << "Can't parse the tree object" << std::endl;
                    return EXIT_FAILURE;
                }
                return EXIT_SUCCESS;
            }
        }
        return EXIT_FAILURE;
    }

private: 
    std::ifstream file;
};
