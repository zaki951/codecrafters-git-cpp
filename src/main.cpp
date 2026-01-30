#include <iostream>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <functional>
#include <vector>
#include "blob.h"
#include "tree.h"
#include "commit.h"
#include "clone.h"

using Commands = std::function<int(int, char**)>;

/**
 * @struct Args
 * @brief Lightweight command-line argument parser for the small git CLI.
 *
 * Populates positional arguments, named options and boolean flags.
 */
struct Args {
    std::vector<std::string> positional;
    std::unordered_map<std::string, std::string> options;
    std::unordered_map<std::string, bool> flags;
    
    /**
     * @brief Parse argv style parameters into an Args instance.
     * @param argc Number of arguments.
     * @param argv Argument vector (program excluded).
     * @param optionsWithValues Map of options that expect a following value.
     * @return Parsed Args object.
     */
    static Args parse(int argc, char* argv[], const std::unordered_map<std::string, bool>& optionsWithValues = {}) {
        Args result;
        
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            
            if (arg.empty() || arg[0] != '-') {
                result.positional.push_back(arg);
                continue;
            }
            
            // Handle --key=value format
            if (arg.find('=') != std::string::npos) {
                auto pos = arg.find('=');
                result.options[arg.substr(0, pos)] = arg.substr(pos + 1);
                continue;
            }
            
            // Check if this option expects a value
            bool expectsValue = optionsWithValues.find(arg) != optionsWithValues.end() && 
                               optionsWithValues.at(arg);
            
            if (expectsValue && i + 1 < argc && argv[i + 1][0] != '-') {
                // Consume next argument as value
                result.options[arg] = argv[++i];
            } else {
                // Treat as flag
                result.flags[arg] = true;
            }
        }
        return result;
    }
    
    std::string get(const std::string& key, const std::string& defaultVal = "") const {
        auto it = options.find(key);
        return it != options.end() ? it->second : defaultVal;
    }
    
    bool has(const std::string& key) const {
        return flags.find(key) != flags.end() || options.find(key) != options.end();
    }
};




/**
 * @brief Handle 'init' command which initializes a new repository in the current directory.
 */
int init_cmd(int argc, char* argv[]) {
    if (init_dir()) {
        return EXIT_SUCCESS;
    }
    
    return EXIT_FAILURE;
}




/**
 * @brief Handle 'cat-file' command (-p) to print an object's payload to stdout.
 */
int cat_file(int argc, char* argv[]) {
    Args args = Args::parse(argc, argv, {{"-p", true}});
    
    std::string file = args.get("-p");
    
    if (file.empty()) {
        std::cerr << "No file provided\n";
        return EXIT_FAILURE;
    }

    BlobReader b(file);
    return b.print();
}


int hash_object(int argc, char* argv[]) {
    Args args = Args::parse(argc, argv);
    
    std::string file = args.positional.empty() ? "" : args.positional[0];
    bool write = args.has("-w");
    
    if (file.empty()) {
        std::cerr << "No file provided\n";
        return EXIT_FAILURE;
    }

    if (write) {
        BlobWriter b {file};
        if (auto hash = b.write_file(); hash.has_value()) {
            std::cout << *hash << std::endl;
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    }

    return EXIT_FAILURE;
}



int ls_tree(int argc, char* argv[]) {
    Args args = Args::parse(argc, argv);
    
    bool name_only = args.has("--name-only");
    std::string tree_hash = args.positional.empty() ? "" : args.positional[0];
    
    if (tree_hash.empty()) {
        std::cerr << "No tree hash provided\n";
        return EXIT_FAILURE;
    }

    TreeReader b(tree_hash);
    return b.print();
}



int write_tree(int argc, char* argv[]) {
    const std::string current_path = ".";
    TreeWriter b(current_path);
    if (auto hash = b.write_file(); hash.has_value()) {
        std::cout << *hash << std::endl;
        return EXIT_SUCCESS;
    }
    return EXIT_FAILURE;
}

int commit_tree(int argc, char* argv[]) {
    Args args = Args::parse(argc, argv, {{"-m", true}, {"-p", true}});
    
    std::string tree_hash = args.positional.empty() ? "" : args.positional[0];
    std::string message = args.get("-m");
    std::string parent = args.get("-p");
    
    if (message.empty() || tree_hash.empty()) {
        std::cerr << "Commit message or hash empty\n";
        return EXIT_FAILURE;
    }
    
    if (!parent.empty()) {
        CommitWriter cw {std::move(tree_hash), std::move(parent), std::move(message)};
        if (auto hash = cw.write_file(); hash.has_value()) {
            std::cout << *hash << std::endl;
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    } else {
        CommitWriter cw {std::move(tree_hash), std::move(message)};
        if (auto hash = cw.write_file(); hash.has_value()) {
            std::cout << *hash << std::endl;
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    }
}


/**
 * @brief Handle 'clone' command: perform an HTTP clone into the specified directory.
 */
int git_clone(int argc, char* argv[]) {
    Args args = Args::parse(argc, argv);
    
    if (args.positional.size() < 2) {
        std::cerr << "Unexpected argument\n";
        return EXIT_FAILURE;
    }
    
    std::string url = args.positional[0];
    std::string directory = args.positional[1];
    
    if (auto http = GitHttp::build(url, directory); http.has_value()) {
        return http->clone();
    }
    return EXIT_FAILURE;
}


static const std::unordered_map<std::string, Commands> Cmds {
    {"init", init_cmd},
    {"cat-file", cat_file},
    {"hash-object", hash_object},
    {"ls-tree", ls_tree},
    {"write-tree", write_tree},
    {"commit-tree", commit_tree},
    {"clone", git_clone}
};



int main(int argc, char *argv[])
{
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    
    if (argc < 2) {
        std::cerr << "No command provided.\n";
        return EXIT_FAILURE;
    }

    std::string command = argv[1];

    if (auto cmd = Cmds.find(command); cmd != Cmds.end()) {
        return cmd->second(argc - 1, argv + 1);
    } else {
        std::cerr << "Unknown command " << command << '\n';
        return EXIT_FAILURE;
    }
    
     return EXIT_SUCCESS;
}
