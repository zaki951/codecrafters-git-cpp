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
        return std::format(
            "parent {}\nauthor {} {} 0000 +0000\ncommitter {} {} 0000 +0000\n\n{}\n",
            parent_sha,
            author.name, author.email,
            committer.name, committer.email,
            message);
    }
};


class CommitWriter {
public:
    CommitWriter() = default;

    CommitWriter(std::string treehash, std::string parent, std::string message) :
        treehash(std::move(treehash)),
        parent(std::move(parent)),
        message(std::move(message))
    {}

    CommitWriter(std::string treehash, std::string message) :
        treehash(std::move(treehash)),
        parent(std::nullopt),
        message(std::move(message))
    {}

    std::string get_message_content() {
        auto p = parent.has_value() ? *parent : "0000000000000000000000000000000000000000";
        CommitMessage msg {
            .parent_sha = p,
            .author     = {"Victor Hugo", "victor.hugo@gmail.com"},
            .committer  = {"Victor Hugo", "victor.hugo@gmail.com"},
            .message    = message
        };
        return std::format("tree {}\n{}", treehash, msg.to_string());
    }

    std::expected<std::string, GitObjectError> write_file() {
        return FileWriter().write_file(COMMIT_PREFIX, get_message_content());
    }

    std::expected<std::string, GitObjectError> write_file_into(const std::string& dir, const std::string& content) {
        if (!content.empty()) {
            return FileWriter(dir).write_file(COMMIT_PREFIX, content);
        } else {
            std::cerr << "content empty" << std::endl;
            return std::unexpected(GitObjectError::InvalidFileContent);
        }
    }

private:
    std::string treehash;
    std::optional<std::string> parent;
    std::string message;
};
