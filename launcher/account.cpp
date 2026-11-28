#include "account.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dpapi.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <vector>

#include "update.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace swbfo::launcher {

namespace {

fs::path account_file(const fs::path& dir) {
    return dir / "state" / "account.dat";
}

// POSTs `body` to `api`/`path`; the JSON answer, or a runtime_error carrying
// the API's message.
json call(const std::string& api, const std::string& path, const json& body) {
    const HttpResponse r = http_post_json(api + "/" + path, body.dump());
    if (r.status == 0) {
        throw std::runtime_error("couldn't reach the account server: " + r.error);
    }
    json answer = json::parse(r.body, nullptr, false);
    if (r.status < 200 || r.status >= 300) {
        if (answer.is_object() && answer.contains("error") && answer["error"].is_string()) {
            throw std::runtime_error(answer["error"].get<std::string>());
        }
        throw std::runtime_error("the account server answered HTTP " + std::to_string(r.status));
    }
    if (!answer.is_object()) {
        throw std::runtime_error("the account server's answer wasn't understood");
    }
    return answer;
}

SignedIn signed_in_from(const json& answer) {
    if (!answer.contains("refresh_token") || !answer["refresh_token"].is_string()) {
        throw std::runtime_error("the account server's answer wasn't understood");
    }
    return {answer["refresh_token"].get<std::string>(), answer.value("display_name", std::string{})};
}

} // namespace

std::optional<SignedIn> load_sign_in(const fs::path& install_dir) {
    std::ifstream in(account_file(install_dir), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::vector<char> sealed((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    DATA_BLOB input{DWORD(sealed.size()), reinterpret_cast<BYTE*>(sealed.data())};
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return std::nullopt;  // another Windows user's, or damaged: sign in again
    }
    const std::string text(reinterpret_cast<const char*>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object() || !j.contains("refresh_token")) {
        return std::nullopt;
    }
    return SignedIn{j.value("refresh_token", std::string{}), j.value("name", std::string{})};
}

void save_sign_in(const fs::path& install_dir, const SignedIn& signed_in) {
    const std::string text = json{{"refresh_token", signed_in.refresh_token}, {"name", signed_in.name}}.dump();
    DATA_BLOB input{DWORD(text.size()), reinterpret_cast<BYTE*>(const_cast<char*>(text.data()))};
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"SWBFO sign-in", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        throw std::runtime_error("couldn't keep the sign-in (error " + std::to_string(GetLastError()) + ")");
    }
    std::error_code ec;
    fs::create_directories(account_file(install_dir).parent_path(), ec);
    const fs::path temp = account_file(install_dir).string() + ".new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(output.pbData), std::streamsize(output.cbData));
    }
    LocalFree(output.pbData);
    fs::rename(temp, account_file(install_dir), ec);
    if (ec) {
        throw std::runtime_error("couldn't keep the sign-in: " + ec.message());
    }
}

void forget_sign_in(const fs::path& install_dir) {
    std::error_code ec;
    fs::remove(account_file(install_dir), ec);
}

SignedIn sign_in(const std::string& api, const std::string& email, const std::string& password) {
    return signed_in_from(call(api, "login", {{"email", email}, {"password", password}, {"client", "launcher"}}));
}

SignedIn refresh(const std::string& api, const std::string& refresh_token) {
    return signed_in_from(call(api, "refresh", {{"refresh_token", refresh_token}}));
}

Join join(const std::string& api, const std::string& refresh_token, const std::string& server) {
    const json answer = call(api, "join", {{"refresh_token", refresh_token}, {"server", server}});
    if (!answer.contains("join_token") || !answer.contains("address")) {
        throw std::runtime_error("the account server's answer wasn't understood");
    }
    return {answer["join_token"].get<std::string>(), answer["address"].get<std::string>()};
}

} // namespace swbfo::launcher
