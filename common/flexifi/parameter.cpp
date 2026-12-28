#include "flexifi/parameter.hpp"

#include <algorithm>

#include "flexifi/html.hpp"

namespace flexifi {
namespace {

const char* input_type(FieldType type) {
    switch (type) {
        case FieldType::Password:
            return "password";
        case FieldType::Number:
            return "number";
        case FieldType::Email:
            return "email";
        case FieldType::Url:
            return "url";
        case FieldType::Hidden:
            return "hidden";
        default:
            return "text";
    }
}

std::string attribute(const char* name, const std::string& value) {
    return std::string(" ") + name + "=\"" + html_escape(value) + "\"";
}

bool is_checked(const std::string& value) {
    std::string lower;
    for (char c : value) {
        lower += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return lower == "1" || lower == "true" || lower == "yes";
}

size_t skip_digits(const std::string& text, size_t at) {
    while (at < text.size() && text[at] >= '0' && text[at] <= '9')
        at++;
    return at;
}

size_t skip_sign(const std::string& text, size_t at) {
    return at < text.size() && (text[at] == '+' || text[at] == '-') ? at + 1 : at;
}

// Such as -1.5e3. Not strtod(), which is larger and accepts more.
bool is_number(const std::string& value) {
    const size_t start = skip_sign(value, 0);
    size_t at = skip_digits(value, start);
    size_t digits = at - start;
    if (at < value.size() && value[at] == '.') {
        const size_t fraction = at + 1;
        at = skip_digits(value, fraction);
        digits += at - fraction;
    }
    if (digits == 0)
        return false;
    if (at < value.size() && (value[at] == 'e' || value[at] == 'E')) {
        const size_t exponent = skip_sign(value, at + 1);
        at = skip_digits(value, exponent);
        if (at == exponent)
            return false;
    }
    return at == value.size();
}

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

bool valid_parameter_id(const std::string& id) {
    if (id.empty() || id.size() > 32 || id == "ssid" || id == "password")
        return false;
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_' || c == '-';
    });
}

std::string render_parameter(const Parameter& p, const std::string& value) {
    const std::string name = attribute("id", p.id) + attribute("name", p.id);
    if (p.type == FieldType::Hidden)
        return "<input type=\"hidden\"" + name + attribute("value", value) + ">";

    std::string html = "<div class=\"form-group\"><label" + attribute("for", p.id) + ">" +
                       html_escape(p.label);
    if (p.required)
        html += " <span class=\"required\">*</span>";
    html += "</label>";

    if (p.type == FieldType::Checkbox) {
        html += "<input type=\"checkbox\"" + name + " value=\"1\"";
        if (is_checked(value))
            html += " checked";
        return html + "></div>";
    }

    // A saved password is not shown, so the user may leave its field empty.
    const bool saved_password = p.type == FieldType::Password && !value.empty();
    const std::string required = p.required && !saved_password ? " required" : "";
    if (p.type == FieldType::Select) {
        html += "<select" + name + required + ">";
        if (!p.required)
            html += "<option value=\"\">-- Select --</option>";
        for (const std::string& option : p.options) {
            html += "<option" + attribute("value", option);
            if (option == value)
                html += " selected";
            html += ">" + html_escape(option) + "</option>";
        }
        return html + "</select></div>";
    }

    std::string limits;
    if (p.max_length > 0)
        limits += attribute("maxlength", std::to_string(p.max_length));
    if (!p.placeholder.empty())
        limits += attribute("placeholder", p.placeholder);
    limits += required;
    if (p.type == FieldType::TextArea) {
        // The browser drops a newline right after the tag.
        return html + "<textarea" + name + limits + " rows=\"3\">\n" + html_escape(value) +
               "</textarea></div>";
    }
    html += "<input" + attribute("type", input_type(p.type)) + name + limits;
    if (p.type != FieldType::Password)
        html += attribute("value", value);
    else if (saved_password && p.placeholder.empty())
        html += attribute("placeholder", "Unchanged");
    if (p.type == FieldType::Number)
        html += " step=\"any\"";
    return html + "></div>";
}

bool keeps_saved_value(const Parameter& parameter, const std::string& submitted) {
    return parameter.type == FieldType::Password && submitted.empty();
}

std::string parameter_error(const Parameter& p, const std::string& value) {
    if (p.type == FieldType::Checkbox)
        return p.required && !is_checked(value) ? p.label + " must be checked" : "";
    if (value.empty())
        return p.required ? p.label + " is required" : "";
    if (p.max_length > 0 && value.size() > p.max_length)
        return p.label + " is too long";
    switch (p.type) {
        case FieldType::Number:
            return is_number(value) ? "" : p.label + " must be a number";
        case FieldType::Email: {
            const size_t at = value.find('@');
            const bool valid = at != 0 && at != std::string::npos && at + 1 < value.size();
            return valid ? "" : p.label + " must be an email address";
        }
        case FieldType::Url: {
            const bool valid = starts_with(value, "http://") || starts_with(value, "https://");
            return valid ? "" : p.label + " must start with http:// or https://";
        }
        case FieldType::Select: {
            const bool valid =
                std::find(p.options.begin(), p.options.end(), value) != p.options.end();
            return valid ? "" : p.label + " is not one of the choices";
        }
        default:
            return "";
    }
}

}  // namespace flexifi
