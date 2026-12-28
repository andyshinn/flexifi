#include <cstdio>
#include <string>

#include "flexifi/html.hpp"
#include "flexifi/parameter.hpp"
#include "flexifi/password.hpp"

using namespace flexifi;

static int failures = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                                 \
        }                                                               \
    } while (0)

static bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

static Parameter field(FieldType type, bool required = false) {
    Parameter p;
    p.id = "field";
    p.label = "A & B";
    p.type = type;
    p.required = required;
    p.options = {"one", "t\"wo"};
    return p;
}

static void test_ids() {
    CHECK(valid_parameter_id("mqtt_server-1"));
    CHECK(valid_parameter_id(std::string(32, 'a')));
    CHECK(!valid_parameter_id(std::string(33, 'a')));
    CHECK(!valid_parameter_id(""));
    CHECK(!valid_parameter_id("ssid"));
    CHECK(!valid_parameter_id("password"));
    CHECK(!valid_parameter_id("a b"));
    CHECK(!valid_parameter_id("a\""));
}

static void test_rendering() {
    CHECK(html_escape("<a href='x'>&\"") == "&lt;a href=&#39;x&#39;&gt;&amp;&quot;");

    std::string html = render_parameter(field(FieldType::Text, true), "\"><script>");
    CHECK(has(html, "A &amp; B"));
    CHECK(has(html, "value=\"&quot;&gt;&lt;script&gt;\""));
    CHECK(has(html, " maxlength=\"40\""));
    CHECK(has(html, " required"));

    html = render_parameter(field(FieldType::Password, true), "secret");
    CHECK(!has(html, "secret"));
    CHECK(!has(html, " required"));
    CHECK(has(render_parameter(field(FieldType::Password, true), ""), " required"));

    CHECK(has(render_parameter(field(FieldType::Checkbox), "1"), " checked"));
    CHECK(has(render_parameter(field(FieldType::Checkbox), "True"), " checked"));
    CHECK(!has(render_parameter(field(FieldType::Checkbox), "0"), " checked"));

    html = render_parameter(field(FieldType::Select), "t\"wo");
    CHECK(has(html, "<option value=\"t&quot;wo\" selected>"));
    CHECK(has(html, "-- Select --"));

    CHECK(has(render_parameter(field(FieldType::TextArea), "</textarea>"),
              ">\n&lt;/textarea&gt;</textarea>"));
    CHECK(!has(render_parameter(field(FieldType::Hidden), "x"), "<label"));
}

static void test_validation() {
    CHECK(parameter_error(field(FieldType::Text), "").empty());
    CHECK(!parameter_error(field(FieldType::Text, true), "").empty());
    CHECK(parameter_error(field(FieldType::Text), std::string(40, 'x')).empty());
    CHECK(!parameter_error(field(FieldType::Text), std::string(41, 'x')).empty());

    for (const char* number : {"1", "-1.5", "1e3", ".5", "-.5", "1E-3", "1e+3"})
        CHECK(parameter_error(field(FieldType::Number), number).empty());
    for (const char* text : {"1-2", "abc", "0x10", " 1", "nan", "-", "e", ".", "1e", "1e+", "+2", "5.", "5.e1", "-.", "--1", "1.2.3", "1x"})
        CHECK(!parameter_error(field(FieldType::Number), text).empty());

    CHECK(parameter_error(field(FieldType::Email), "a@b").empty());
    CHECK(!parameter_error(field(FieldType::Email), "@b").empty());
    CHECK(!parameter_error(field(FieldType::Email), "a@").empty());
    CHECK(parameter_error(field(FieldType::Url), "https://x").empty());
    CHECK(!parameter_error(field(FieldType::Url), "x").empty());
    CHECK(parameter_error(field(FieldType::Select), "one").empty());
    CHECK(!parameter_error(field(FieldType::Select), "three").empty());
    CHECK(parameter_error(field(FieldType::Checkbox), "0").empty());
    CHECK(!parameter_error(field(FieldType::Checkbox, true), "0").empty());

    CHECK(keeps_saved_value(field(FieldType::Password), ""));
    CHECK(!keeps_saved_value(field(FieldType::Password), "x"));
    CHECK(!keeps_saved_value(field(FieldType::Text), ""));
}

static void test_password() {
    static uint32_t next = 0;
    const std::string password = random_password(200, [] { return next++; });
    CHECK(password.size() == 200);
    CHECK(password.find_first_of("0O1lI") == std::string::npos);
}

int main() {
    test_ids();
    test_rendering();
    test_validation();
    test_password();
    std::puts(failures ? "FAILED" : "ok");
    return failures != 0;
}
