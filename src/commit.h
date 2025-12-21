#pragma once

#include <format>
#include "file.h"



struct Author {
    std::string name;
    std::string email;
};

struct CommitMessage {
    std::string parent_sha;
    Author author;
    Author committer;
    std::string message;


    std::string to_string() const {
        auto content =  std::format("parent {}\nauthor {} {} 0000 +0000\ncommitter {} {} 0000 +0000\n\n{}\n", 
            parent_sha, 
            author.name,
            author.email,
            committer.name,
            committer.email,
            message);
        return content;
    }
};



class CommitWriter : public FileWriter {
public :
    CommitWriter(std::string treehash, std::string parent, std::string message) :
        treehash(std::move(treehash)),
        parent(std::move(parent)),
        message(std::move(message))
    {    

    }
    CommitWriter(std::string treehash, std::string message) :
        treehash(std::move(treehash)),
        parent(std::nullopt),
        message(std::move(message))
    {    

    }



    std::string get_message_content() {
        auto p = parent.has_value() ? *parent : "0000000000000000000000000000000000000000";
        // TODO: check parent sie 
        CommitMessage msg {
            .parent_sha = p,
            .author = {"Victor Hugo", "victor.hugo@gmail.com"},
            .committer = {"Victor Hugo", "victor.hugo@gmail.com"},
            .message = message
        };

        auto content = msg.to_string();

        return std::format("tree {}\n{}", treehash ,content);
    }





    std::expected<std::string, GitObjectError>  write_file() {
        return FileWriter().write_file("commit ", get_message_content());
    }

private:
    std::string treehash;
    std::optional<std::string> parent;
    std::string message;
};