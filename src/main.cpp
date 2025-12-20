#include <iostream>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <functional>
#include "blob.h"
#include "tree.h"

using Commands = std::function<int(std::vector<std::string>)>;




int init_cmd(std::vector<std::string>) {
    try {
        std::filesystem::create_directory(".git");
        std::filesystem::create_directory(".git/objects");
        std::filesystem::create_directory(".git/refs");

        std::ofstream headFile(".git/HEAD");
        if (headFile.is_open()) {
            headFile << "ref: refs/heads/main\n";
            headFile.close();
        } else {
            std::cerr << "Failed to create .git/HEAD file.\n";
            return EXIT_FAILURE;
        }

        std::cout << "Initialized git directory\n";
        return EXIT_SUCCESS;
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << e.what() << '\n';
        return EXIT_FAILURE;
    }
}




int cat_file(std::vector<std::string> args) {
    enum class CatState {
        PMode,
        None
    };
    CatState state = CatState::None;

    auto read_state = [&] (std::string_view event) {
        if (state != CatState::None) {
            return;
        } 
        
        if (event == "-p") {
            state = CatState::PMode;
        }
    };


    auto cat_blobfile = [](std::string_view file) {
        BlobReader b(file);
        return b.print();
    };

    for (int i = 0; i < args.size() - 1; ++i) {
        auto& event = args[i];
        read_state(event);
        auto& arg = args[i + 1];
        if (state == CatState::PMode) {
            return cat_blobfile(arg);
        } else {
            return EXIT_FAILURE;
        }
    }

    return EXIT_FAILURE;
}


int hash_object(std::vector<std::string> args) {
    enum class HashState {
        WMode,
        None
    };
    HashState state = HashState::None;

    auto read_state = [&] (std::string_view event) {
        if (state != HashState::None) {
            return;
        } 
        
        if (event == "-w") {
            state = HashState::WMode;
        }
    };


    auto create_hobject = [](std::string_view file) {
        BlobWriter b {std::string(file)};
        if (auto hash = b.write_file(); hash.has_value()) {
            std::cout << *hash << std::endl;
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    };

    for (int i = 0; i < args.size() - 1; ++i) {
        auto& event = args[i];
        read_state(event);
        auto& arg = args[i + 1];
        if (state == HashState::WMode) {
            return create_hobject(arg);
        } else {
            std::cerr << "Unknown option\n";
            return EXIT_FAILURE;
        }
    }

    return EXIT_FAILURE;
}

int ls_tree(std::vector<std::string> args) {
    enum class TreeState {
        NameOnly,
        None
    };
    TreeState state = TreeState::None;

    auto read_state = [&] (std::string_view event) {
        if (state != TreeState::None) {
            return;
        } 
        
        if (event == "--name-only") {
            state = TreeState::NameOnly;
        }
    };


    auto lstree = [](std::string_view file) {
        TreeReader b(file);
        return b.print();
    };

    for (int i = 0; i < args.size() - 1; ++i) {
        auto& event = args[i];
        read_state(event);
        auto& arg = args[i + 1];
        if (state == TreeState::NameOnly) {
            return lstree(arg);
        } else {
            std::cerr << "Unknown option\n";
            return EXIT_FAILURE;
        }
    }

    return EXIT_FAILURE;
}



int write_tree(std::vector<std::string> args) {
    const std::string current_path = ".";
    auto wtree = [current_path]() {
        TreeWriter b(current_path);
        if (auto hash = b.write_file(); hash.has_value()) {
            std::cout << *hash << std::endl;
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    };

    if (!args.empty()) {
        std::cerr << "Unexpected argument\n";
        return EXIT_FAILURE;
    }

    return wtree();
}


static const std::unordered_map<std::string_view, Commands> Cmds {
    {"init", init_cmd},
    {"cat-file", cat_file},
    {"hash-object", hash_object},
    {"ls-tree", ls_tree},
    {"write-tree", write_tree}
};



int main(int argc, char *argv[])
{
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;

    std::cerr << "Logs from your program will appear here!\n";

    
    if (argc < 2) {
        std::cerr << "No command provided.\n";
        return EXIT_FAILURE;
    }

    std::string command = argv[1];
    std::vector<std::string> args;
    for (int i = 2; i < argc; ++i) {
        args.push_back(argv[i]);
    }

    if (auto cmd = Cmds.find(command); cmd != Cmds.end()) {
        return cmd->second(std::move(args));
    } else {
        std::cerr << "Unknown command " << command << '\n';
        return EXIT_FAILURE;
    }
    
     return EXIT_SUCCESS;
}
