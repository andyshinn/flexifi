// Which setup page is served. Built with and without the built-in pages.
#include <cstdio>
#include <string>
#include <string_view>

// The tests stand in for the task, whose state is private.
#include <functional>
#include <mutex>
#include <optional>
#include <vector>
#define private public
#include "core.hpp"
#undef private

namespace flexifi {
esp_err_t DnsResponder::start(esp_netif_t*) {
    return ESP_OK;
}
void DnsResponder::stop() {
    pcb_ = nullptr;  // or Clang calls it unused
}
}  // namespace flexifi

using namespace flexifi;

static int failures = 0;
#define CHECK(x)                                           \
    do {                                                   \
        if (!(x)) {                                        \
            failures++;                                    \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        }                                                  \
    } while (0)

#if CONFIG_FLEXIFI_BUILTIN_PAGES
// What EMBED_FILES does. Without the pages these symbols are missing, so a use fails to link.
#define EMBED(name, file)                         \
    __asm__(".data\n"                             \
            ".globl _binary_" #name "_start\n"    \
            ".globl _binary_" #name "_end\n"      \
            "_binary_" #name "_start:\n"          \
            ".incbin \"" WEB_DIR "/" file "\"\n" \
            "_binary_" #name "_end:\n"            \
            ".byte 0\n"                           \
            ".text\n")
EMBED(modern_html, "templates/modern.html");
EMBED(classic_html, "templates/classic.html");
EMBED(minimal_html, "templates/minimal.html");
EMBED(modern_css, "css/modern.css");
EMBED(classic_css, "css/classic.css");
EMBED(minimal_css, "css/minimal.css");
EMBED(portal_js, "js/portal.js");
#endif

// Placeholders and a zero byte, which must arrive as they are.
static constexpr std::string_view kPage("<p>{{TITLE}}\0{{CSS_MODERN}}</p>", 31);

// The task does not run here, but the destructor waits for its end.
struct TestCore : Core {
    ~TestCore() {
        if (done_)
            xSemaphoreGive(done_);
    }
};

static Options options_with(std::string_view page) {
    static int server;
    Options options;
    options.server = &server;
    options.page = page;
    return options;
}

static httpd_req_t get(const char* uri) {
    httpd_req_t req;
    const httpd_uri_t& route = fake::routes.at(uri);
    req.user_ctx = route.user_ctx;
    CHECK(route.handler(&req) == ESP_OK);
    CHECK(req.finished);
    CHECK(req.headers["Cache-Control"] == "no-store");
    return req;
}

static httpd_req_t get_page(const char* uri) {
    httpd_req_t req = get(uri);
    CHECK(req.type == "text/html; charset=utf-8");
    CHECK(req.headers["X-Frame-Options"] == "DENY");
    return req;
}

static std::vector<Parameter> parameters() {
    return {{.id = "server", .label = "Server", .default_value = "a\"b"},
            {.id = "key", .label = "Key", .default_value = "secret", .type = FieldType::Password},
            {.id = "tls", .label = "TLS", .default_value = "yes", .type = FieldType::Checkbox}};
}

// Own pages read the values here, so it must work without the built-in pages too.
static void test_status() {
    for (const bool declared : {false, true}) {
        TestCore core;
        Options options = options_with(kPage);
        if (declared)
            options.parameters = parameters();
        CHECK(core.begin(options, {}) == ESP_OK);
        register_routes(core);
        const std::string body = get("/status").body;
        const std::string values = R"(,"parameters":{"server":"a\"b","tls":"1"}})";
        CHECK((body.find(values) != std::string::npos) == declared);
        CHECK((body.find("parameters") != std::string::npos) == declared);
        CHECK(body.find("secret") == std::string::npos);
        unregister_routes(core);
    }
}

static void test_own_page(bool gzip) {
    TestCore core;
    Options options = options_with(kPage);
    options.page_gzip = gzip;
    options.theme = "classic";
    CHECK(core.begin(options, {}) == ESP_OK);
    register_routes(core);
    CHECK(fake::routes.size() == 7);
    for (const char* uri : {"/", "/portal"}) {
        httpd_req_t req = get_page(uri);
        CHECK(req.body == kPage);
        CHECK(req.sent_from == kPage.data());  // not copied
        CHECK(req.headers.count("Content-Encoding") == gzip);
        CHECK(!gzip || req.headers["Content-Encoding"] == "gzip");
    }
    // Compressed bytes without the header that says so must not go out.
    if (gzip) {
        fake::max_resp_headers = 2;
        httpd_req_t req;
        req.user_ctx = &core;
        CHECK(fake::routes.at("/").handler(&req) == ESP_FAIL);
        CHECK(!req.finished && req.body.empty());
        fake::max_resp_headers = 8;
    }
    unregister_routes(core);
    CHECK(fake::routes.empty());
}

#if CONFIG_FLEXIFI_BUILTIN_PAGES
static void test_builtin_page() {
    TestCore core;
    Options options = options_with({});
    options.title = "<My device>";
    options.theme = "classic";
    options.parameters = parameters();
    CHECK(core.begin(options, {}) == ESP_OK);
    register_routes(core);
    httpd_req_t req = get_page("/");
    CHECK(req.headers.count("Content-Encoding") == 0);
    CHECK(req.body.find("&lt;My device&gt;") != std::string::npos);
    CHECK(req.body.find("function waitForConnection") != std::string::npos);
    CHECK(req.body.find("{{") == std::string::npos);
    CHECK(req.body.find("value=\"a&quot;b\"") != std::string::npos);
    CHECK(req.body.find("secret") == std::string::npos);
    unregister_routes(core);
}
#else
static void test_page_is_required() {
    TestCore core;
    CHECK(core.begin(options_with({}), {}) == ESP_ERR_INVALID_ARG);
    CHECK(core.begin(options_with(kPage), {}) == ESP_OK);  // the failure left nothing behind
}
#endif

int main() {
    test_own_page(false);
    test_own_page(true);
    test_status();
#if CONFIG_FLEXIFI_BUILTIN_PAGES
    test_builtin_page();
#else
    test_page_is_required();
#endif
    printf("%d failed\n", failures);
    return failures != 0;
}
