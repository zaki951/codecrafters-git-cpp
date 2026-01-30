#pragma once

#include <iostream>
#include "error.h"
#include <print>

/**
 * @file common.h
 * @brief Common constants and utility functions used across the project.
 */

/** @brief Prefix for object storage within a .git directory. */
constexpr std::string_view GIT_OBJECT_PREFIX = ".git/objects/";


/**
 * @def DBG
 * @brief Debug helper that prints file, function and line with a message.
 */
#define DBG(fmt, ...) \
    std::println("[{}:{}:{}] " fmt, __FILE_NAME__, __FUNCTION__, __LINE__ __VA_OPT__(,) __VA_ARGS__)


/**
 * @brief Initialize a bare repository structure under the given parent path.
 *
 * This creates the minimal directories and a HEAD file pointing to refs/heads/main.
 * @param parent Path under which the .git directory will be created (default: "./").
 * @return true on success, false on failure.
 */
bool init_dir(const std::string& parent = "./") {
    try {
        std::filesystem::create_directory(parent + ".git");
        std::filesystem::create_directory(parent + ".git/objects");
        std::filesystem::create_directory(parent + ".git/refs");

        std::ofstream headFile(parent +".git/HEAD");
        if (headFile.is_open()) {
            headFile << "ref: refs/heads/main\n";
            headFile.close();
        } else {
            std::cerr << "Failed to create .git/HEAD file.\n";
            return false;
        }

        std::cout << "Initialized git directory\n";
        return true;
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << e.what() << '\n';
        return false;
    }
}


constexpr std::string_view BLOB_PREFIX = "blob ";
constexpr std::string_view COMMIT_PREFIX = "commit ";
constexpr std::string_view TREE_PREFIX = "tree ";