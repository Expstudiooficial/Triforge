#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace triforge::providers {
enum class Provider { OpenAI, Gemini, Claude, Groq, Compatible };
enum class Auth { Bearer, GoogleKey, AnthropicKey };
enum class Dialect { Responses, Interactions, Messages, ChatCompletions };
struct Request {
    std::string url;
    Auth auth{};
    std::string body; // empty for GET, otherwise POST JSON
    Dialect dialect{};
};
struct Response { int status = 0; std::string body; };
// A trusted, synchronous transport must use verified TLS, no redirection,
// no request/response logging, and bounded size/time. Never retain the key.
using Transport = std::function<Response(const Request&,std::string_view)>;
struct Model {
    std::string id, displayName;
    std::vector<std::string> reasoningLevels;
    std::string evidence; // capability source, never a guess
    bool generationAdvertised = false; // only where listing confirms it
};
struct Catalog {
    bool ok = false;
    std::string error;
    std::vector<Model> models;
};
struct TextResult { bool ok = false; std::string text, error; };

class Session final {
public:
    // The optional custom base must be an owner-entered HTTPS API base URL.
    // The origin is immutable; switching providers requires a fresh session.
    Session(Provider provider, std::string_view apiKey, std::string customBase = {},
            bool ownerApprovedCustomDestination = false);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;
    void clear() noexcept;
    bool configured() const noexcept { return !key_.empty() && !base_.empty(); }
    const std::string& destination() const noexcept { return base_; }
    Catalog refresh(const Transport& transport);
    // Model must have been discovered in this session. Empty effort means
    // use provider default; unsupported explicit effort never leaves device.
    TextResult sendText(const Transport& transport, std::string_view model,
                        std::string_view prompt, unsigned outputTokens,
                        std::string_view effort = {});
private:
    Provider provider_;
    std::string base_;
    std::vector<char> key_;
    std::vector<Model> catalog_;
    Response perform(const Transport&, const Request&) const;
    Request listRequest(std::string_view cursor) const;
    Request inferenceRequest(const Model&, std::string_view, unsigned, std::string_view) const;
};
#ifdef TRIFORGE_PROVIDER_HAS_CURL
// Uses no environment proxy, TLS verification, no redirects and bounded time/body.
Response curlTransport(const Request&, std::string_view key);
#endif
} // namespace triforge::providers
