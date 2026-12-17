#include <string>

#include "swbfo/core/name_rules.h"
#include "test.h"

using swbfo::core::character_name_problem;

int main() {
    // Names people pick, including ones holding an offensive term inside an innocent word.
    for (const char* ok : {"Luke Skywalker", "Cassian Andor", "Qui-Gon Jinn", "Ki-Adi-Mundi", "Plo Koon", "Shaak Ti",
                           "Asajj Ventress", "Bossk", "Nien Nunb", "Dexter Jettster", "Grand Moff Tarkin", "O'Brien",
                           "Count Dooku", "Leia Organa", "Kit Fisto", "R2 Dee", "TK-42", "Torpedo", "Atwater",
                           "Hannigan", "Milford", "Fukuda", "Ashita", "Montenegro", "Dickens", "Sexton", "Spicer",
                           "Analise", "Zuckuss", "Hondo Ohnaka", "Ax"}) {
        const std::string why = character_name_problem(ok);
        if (!why.empty()) std::printf("refused %s: %s\n", ok, why.c_str());
        CHECK(why.empty());
    }
    const std::string offensive = character_name_problem("Hitler");
    CHECK(offensive.find("offensive") != std::string::npos);
    // Offensive words, however they're dressed up.
    for (const char* bad : {"Hitler", "Nazi Lord", "Fu ck Me", "Fu-ck Off", "Sh1t", "D1ck", "B0ner", "Big Ass", "Ass",
                            "Fuuck Ya", "Hitler2", "Holocaust", "Sly Kike", "Mr Penis", "K K K"}) {
        const std::string why = character_name_problem(bad);
        if (why != offensive) std::printf("let through or wrong reason %s: %s\n", bad, why.c_str());
        CHECK(why == offensive);
    }
    // Passing for staff.
    for (const char* staff : {"Admin", "Server Admin", "GM Bob", "Moderator Kel", "SWBFO Team", "Dev Ren", "Support"}) {
        const std::string why = character_name_problem(staff);
        if (why.find("staff") == std::string::npos) std::printf("staff name %s: %s\n", staff, why.c_str());
        CHECK(why.find("staff") != std::string::npos);
    }
    // Shape.
    CHECK(!character_name_problem("x").empty());
    CHECK(!character_name_problem("Abcdefghij Klmnopqrst").empty());  // 21
    CHECK(character_name_problem("Abcdefghi Klmnopqrst").empty());    // 20
    CHECK(!character_name_problem("Bob_Smith").empty());
    CHECK(!character_name_problem("1Bob").empty());
    CHECK(!character_name_problem("Bob  Smith").empty());
    CHECK(!character_name_problem("Bob- Smith").empty());
    CHECK(!character_name_problem("Bob Smith-").empty());
    CHECK(!character_name_problem("Bob Smith Jones Lee").empty());  // 4 words
    CHECK(!character_name_problem("Booob").empty());                // a letter 3 times
    CHECK(!character_name_problem("Bob123").empty());               // 3 digits
    CHECK(!character_name_problem("Bob\xc3\xa9").empty());          // not ASCII
    return swbfo::test::finish("name_rules_test");
}
