#pragma once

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
#include <filesystem>
#include <algorithm>

enum class FileMode : uint32_t {
    RegularFile = 0100644,
    Executable = 0100755,
    Symlink = 0120000,
    Directory = 040000

};

std::string as_string(FileMode mode) {
    std::ostringstream oss;
    oss << std::oct << static_cast<uint32_t>(mode);
    return oss.str();
}


std::optional<std::string> set_filemode(std::string_view path) {
    std::filesystem::file_status st = std::filesystem::status(path);

    if (std::filesystem::is_symlink(path)) {
        return "120000";
    } else if (std::filesystem::is_directory(path)) {
        return "40000";
    } else if(std::filesystem::is_regular_file(path)) {
        auto perms = st.permissions();
        if ((perms & std::filesystem::perms::owner_exec) != std::filesystem::perms::none ||
            (perms & std::filesystem::perms::group_exec) != std::filesystem::perms::none ||
            (perms & std::filesystem::perms::others_exec) != std::filesystem::perms::none) {
            return "100755";
        }
        return "100644";
    } else {
        return std::nullopt;
    }
}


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

/**
     * @brief Parse tree content into a list of TreeElement entries.
     * @param s Raw tree object payload (after header has been removed).
     * @return Vector of parsed TreeElement or unexpected(EXIT_FAILURE) on parse error.
     */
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

/**
 * @brief Reader for tree objects (lists tree entries).
 */
class TreeReader {
public :
    /**
     * @brief Construct a TreeReader from a hex SHA-1.
     */
    TreeReader(std::string_view hash) : 
        file (get_file_from_hash(hash).c_str(), std::ios::binary) {    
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

    int print() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        if (auto value = FileReader::decompress_git_object(compressed); value.has_value()) {
            if (auto finals = FileReader::remove_prefix(*value, TREE_PREFIX); finals.has_value()) {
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


/**
 * @brief Writer that builds a tree object for a filesystem directory.
 */
class TreeWriter {
public:
    /**
     * @brief Construct a TreeWriter for a given directory path.
     */
    TreeWriter(std::string path) : path(std::move(path)) {

    }

    static std::expected<std::string, GitObjectError>  create_tree_file_from_content(const std::string& dir, const std::string& content) {
        if (!content.empty()) {
            return FileWriter(dir).write_file(TREE_PREFIX, content);
        } else {
            std::cerr << "content empty" << std::endl;
            return std::unexpected(GitObjectError::InvalidFileContent);
        }
    }

    bool ignore(const std::filesystem::path& p) {
        auto name = p.filename().string();
        return !name.empty() && name[0] == '.';
    }

    std::expected<std::string, GitObjectError> write_file() {
        using directory_iterator = std::filesystem::directory_iterator;
        std::vector<TreeElement> file_content;
        for (const auto& entry : directory_iterator(path)) {
            auto p = entry.path();
            if (ignore(p)) {
                continue;
            }
    
            if (std::filesystem::is_regular_file(entry)) {
                BlobWriter b (p.string());
                if (auto line = write_into(b, p); line.has_value()) {
                    file_content.push_back(*line);
                }
            } else {
                TreeWriter b (p);
                if (auto line = write_into(b, p); line.has_value()) {
                    file_content.push_back(*line);
                }            
            }
        }

        std::sort(file_content.begin(), file_content.end(), [](auto& el1, auto& el2) {
            return el1.name < el2.name;
        });

        auto file_content_to_string = [&] {
            std::string content;
            for (auto& el : file_content) {
                std::string s(reinterpret_cast<const char*>(el.sha.data()), el.sha.size());
                content += as_string(el.mode) + " " + el.name + '\0';
                content.append(s);
            }

            return content;

        };
        return write_dir(file_content_to_string());
    }

    std::expected<std::string, GitObjectError> write_dir(const std::string& fcontent) {
        return FileWriter().write_file(TREE_PREFIX, fcontent);
    }

private:

    template <typename Writer, typename Path>
    std::expected<TreeElement, GitObjectError> write_into(Writer& b, const Path& p) {
        std::string file_line;
        if (auto hash = b.write_file(); hash.has_value()) {
            if (auto mode = set_filemode(p.string()); mode.has_value()) {
                return TreeElement  {
                    .mode = *get_filemode(*mode),
                    .name = p.filename().string(),
                    .sha = crypto::Sha1::hex_to_bytes_array(*hash)
                };
            } else {
                return std::unexpected(GitObjectError::InvalidFileMode);
            }
        } else {
            return std::unexpected(hash.error());
        }
    }

    std::string path;
};