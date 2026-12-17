// The public galaxy data as one JSON document (docs/BACKEND.md, Public galaxy data), for the
// website: faction balance, leaderboards and a profile per character, from the character
// database opened read-only (the server keeps writing it), with the live server's status file.
//
//   swbfo_public_export --db <file> [--status-file <file>] [--game <game dir>] [--out <file>]
//
// Run from the game folder, or give --game: its professions/professions.ini gives the levels.
// Prints the document to stdout unless --out is given (written through a temporary file).
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

#include "public_export.h"
#include "public_status.h"

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::string db, status, game = ".", out;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--db" && has) db = argv[++i];
        else if (arg == "--status-file" && has) status = argv[++i];
        else if (arg == "--game" && has) game = argv[++i];
        else if (arg == "--out" && has) out = argv[++i];
        else {
            std::cerr << "usage: swbfo_public_export --db <file> [--status-file <file>] [--game <game dir>] [--out <file>]\n";
            return 2;
        }
    }
    if (db.empty()) {
        std::cerr << "swbfo_public_export: --db is required\n";
        return 2;
    }
    try {
        swbfo::core::ProfessionBook professions;
        professions.load(fs::path(game) / "professions" / "professions.ini");
        swbfo::pub::ExportOptions options;
        options.database = db;
        options.professions = &professions;
        if (!status.empty()) options.status_file = status;
        options.now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string json = swbfo::pub::export_public(options);
        if (out.empty()) {
            std::fwrite(json.data(), 1, json.size(), stdout);
        } else if (!swbfo::pub::write_file_atomic(out, json)) {
            std::cerr << "swbfo_public_export: cannot write " << out << "\n";
            return 1;
        }
    } catch (const std::exception& error) {
        std::cerr << "swbfo_public_export: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
