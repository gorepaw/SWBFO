#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace swbfo::launcher {

// Signing in to the accounts API (docs/BACKEND.md) and getting a join token
// for a game server. The API's errors come back as std::runtime_error, worded
// for the player.

// The sign-in kept between runs: a refresh token (30 days, rotated on use),
// stored in state/account.dat encrypted with Windows DPAPI (only this Windows
// user can read it), and the account's display name.
struct SignedIn {
    std::string refresh_token;
    std::string name;
};
std::optional<SignedIn> load_sign_in(const std::filesystem::path& install_dir);
void save_sign_in(const std::filesystem::path& install_dir, const SignedIn& signed_in);
void forget_sign_in(const std::filesystem::path& install_dir);

// `api` is the API's base URL (e.g. https://swbfo.com/api).
SignedIn sign_in(const std::string& api, const std::string& email, const std::string& password);
// A fresh refresh token for the one given (which stops working).
SignedIn refresh(const std::string& api, const std::string& refresh_token);

struct Join {
    std::string token;    // the join token: the game sends it in its Hello
    std::string address;  // host:port to connect to
};
Join join(const std::string& api, const std::string& refresh_token, const std::string& server);

} // namespace swbfo::launcher
