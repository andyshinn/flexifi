#include <cstdio>
#include <string>
#include <string_view>

#include "core.hpp"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "flexifi/html.hpp"
#include "lwip/sockets.h"
#include "sdkconfig.h"
#include "text.hpp"

#if CONFIG_FLEXIFI_BUILTIN_PAGES
#define EMBEDDED(name)                                               \
    extern const char name##_start[] asm("_binary_" #name "_start"); \
    extern const char name##_end[] asm("_binary_" #name "_end")

EMBEDDED(modern_html);
EMBEDDED(classic_html);
EMBEDDED(minimal_html);
EMBEDDED(modern_css);
EMBEDDED(classic_css);
EMBEDDED(minimal_css);
EMBEDDED(portal_js);
#endif

namespace flexifi {
namespace {

const char* TAG = "flexifi";
constexpr int64_t kBodyTimeoutUs = 2000000;

#if CONFIG_FLEXIFI_BUILTIN_PAGES
struct Theme {
    std::string_view name;
    std::string_view html;
    std::string_view css;
};

#define VIEW(name) std::string_view(name##_start, name##_end - name##_start)

Theme find_theme(std::string_view name) {
    if (name == "classic")
        return {name, VIEW(classic_html), VIEW(classic_css)};
    if (name == "minimal")
        return {name, VIEW(minimal_html), VIEW(minimal_css)};
    return {"modern", VIEW(modern_html), VIEW(modern_css)};
}
#endif

Core& core_of(httpd_req_t* req) {
    return *static_cast<Core*>(req->user_ctx);
}

// An empty chunk would end the response.
bool send_part(httpd_req_t* req, std::string_view part) {
    return part.empty() || httpd_resp_send_chunk(req, part.data(), part.size()) == ESP_OK;
}

esp_err_t send_json(httpd_req_t* req, const std::string& json) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json.data(), json.size());
}

esp_err_t send_result(httpd_req_t* req, bool success, std::string_view message) {
    return send_json(req,
                     std::string("{\"success\":") + (success ? "true" : "false") +
                         ",\"message\":" + json_string(message) + "}");
}

#if CONFIG_FLEXIFI_BUILTIN_PAGES
bool send_placeholder(httpd_req_t* req, std::string_view name, const Theme& theme) {
    if (name == "TITLE")
        return send_part(req, html_escape(core_of(req).options().title));
    if (name == "STATUS") {
        return send_part(req, "<div class=\"status ready\">🔧 Ready to configure</div>");
    }
    if (name.starts_with("CSS_"))
        return send_part(req, theme.css);
    if (name == "JS_PORTAL") {
        return send_part(req, "window.flexifiWsPath = '';\n") && send_part(req, VIEW(portal_js));
    }
    if (name == "CUSTOM_PARAMETERS") {
        for (const Parameter& p : core_of(req).options().parameters) {
            if (!send_part(req, render_parameter(p, core_of(req).parameter(p.id))))
                return false;
        }
    }
    return true;  // NETWORKS is filled in by the script
}

// Streams the template from flash and fills in the {{PLACEHOLDERS}} on the way.
esp_err_t send_builtin_page(httpd_req_t* req) {
    const Theme theme = find_theme(core_of(req).options().theme);
    std::string_view rest = theme.html;
    while (true) {
        const size_t open = rest.find("{{");
        const size_t close = rest.find("}}", open);
        if (open == std::string_view::npos || close == std::string_view::npos)
            break;
        if (!send_part(req, rest.substr(0, open)) ||
            !send_placeholder(req, rest.substr(open + 2, close - open - 2), theme)) {
            return ESP_FAIL;
        }
        rest.remove_prefix(close + 2);
    }
    if (!send_part(req, rest))
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}
#endif

esp_err_t get_page(httpd_req_t* req) {
    const Options& options = core_of(req).options();
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
#if CONFIG_FLEXIFI_BUILTIN_PAGES
    if (options.page.empty())
        return send_builtin_page(req);
#endif
    // The server may be set up for too few headers. Without this one the page would be garbage.
    if (options.page_gzip && httpd_resp_set_hdr(req, "Content-Encoding", "gzip") != ESP_OK) {
        ESP_LOGE(TAG, "page_gzip needs max_resp_headers of at least 3");
        return ESP_FAIL;
    }
    return httpd_resp_send(req, options.page.data(), options.page.size());
}

esp_err_t get_scan(httpd_req_t* req) {
    uint32_t wait_ms = 0;
    switch (core_of(req).request_scan(wait_ms)) {
        case ESP_OK:
            return send_result(req, true, "Scan initiated");
        case ESP_ERR_NOT_FINISHED:
            return send_result(req,
                               false,
                               "Scan throttled. Please wait " + std::to_string(wait_ms / 1000 + 1) +
                                   " more seconds.");
        default:
            return send_result(req, false, "Busy. Please try again.");
    }
}

esp_err_t get_status(httpd_req_t* req) {
    const PortalStatus status = core_of(req).portal_status();
    const char* wifi = status.wifi == WifiState::Connected    ? "connected"
                       : status.wifi == WifiState::Connecting ? "connecting"
                                                              : "disconnected";
    std::string json = "{\"wifi_state\":\"";
    json += wifi;
    json += "\",\"ssid\":" + json_string(status.ssid);
    json += ",\"ip\":" + json_string(status.ip);
    json += ",\"scan_in_progress\":";
    json += status.scanning ? "true" : "false";
    json += ",\"connect_state\":\"";
    json += status.connect_state;
    json += "\",\"reset_state\":\"";
    json += status.reset_state;
    json += '"';
    const std::vector<Parameter>& parameters = core_of(req).options().parameters;
    if (!parameters.empty()) {
        json += ",\"parameters\":{";
        const char* separator = "";
        for (const Parameter& p : parameters) {
            if (p.type == FieldType::Password)
                continue;
            json += separator + json_string(p.id) + ":" + json_string(core_of(req).parameter(p.id));
            separator = ",";
        }
        json += '}';
    }
    json += '}';
    return send_json(req, json);
}

esp_err_t get_networks(httpd_req_t* req) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    std::string part = "{\"networks\":[";
    for (const ScanNetwork& network : core_of(req).scan_results()) {
        if (!valid_utf8(network.ssid))
            continue;  // the page could not send this name back unchanged
        part += "{\"ssid\":" + json_string(network.ssid) +
                ",\"rssi\":" + std::to_string(network.rssi) +
                ",\"secure\":" + (network.secured ? "true" : "false") + "}";
        if (!send_part(req, part))
            return ESP_FAIL;
        part = ",";
    }
    part = part == "," ? "]}" : part + "]}";
    if (!send_part(req, part))
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

// Length of the body, or SIZE_MAX if it is chunked, malformed or over 9999 bytes. Reads the header
// text because the server cuts Content-Length down to 32 bits.
size_t body_length(httpd_req_t* req) {
    if (httpd_req_get_hdr_value_len(req, "Transfer-Encoding") != 0)
        return SIZE_MAX;
    char text[5];
    // ESP-IDF does not report a value cut short by one byte, so check the length first.
    if (httpd_req_get_hdr_value_len(req, "Content-Length") >= sizeof(text))
        return SIZE_MAX;
    const esp_err_t err = httpd_req_get_hdr_value_str(req, "Content-Length", text, sizeof(text));
    if (err == ESP_ERR_NOT_FOUND)
        return 0;
    if (err != ESP_OK || text[0] == '\0')
        return SIZE_MAX;
    size_t length = 0;
    for (const char* c = text; *c; c++) {
        if (*c < '0' || *c > '9')
            return SIZE_MAX;
        length = length * 10 + (*c - '0');
    }
    return length;
}

// The server's own timeout is per read, so a slow client could hold it much longer.
bool read_body(httpd_req_t* req, std::string& body) {
    const int fd = httpd_req_to_sockfd(req);
    timeval usual;
    socklen_t size = sizeof(usual);
    if (getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &usual, &size) != 0)
        return false;
    const int64_t deadline = esp_timer_get_time() + kBodyTimeoutUs;
    for (size_t received = 0; received < body.size();) {
        const int64_t left_ms = (deadline - esp_timer_get_time()) / 1000;
        if (left_ms <= 0)
            return false;
        const timeval wait = {.tv_sec = static_cast<time_t>(left_ms / 1000),
                              .tv_usec = static_cast<suseconds_t>(left_ms % 1000 * 1000)};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
        const int n = httpd_req_recv(req, body.data() + received, body.size() - received);
        if (n <= 0)
            return false;
        received += n;
    }
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &usual, sizeof(usual));
    return true;
}

esp_err_t post_connect(httpd_req_t* req) {
    const size_t length = body_length(req);
    if (length > max_connect_body(core_of(req).options().parameters))
        return ESP_FAIL;
    std::string body(length, '\0');
    if (!read_body(req, body))
        return ESP_FAIL;

    std::string ssid, password;
    if (form_field(body, "ssid", ssid) != FormField::Found ||
        form_field(body, "password", password) != FormField::Found) {
        return send_result(req, false, "Invalid request");
    }
    ParameterValues parameters;
    const std::string error = core_of(req).read_parameters(body, parameters);
    if (!error.empty())
        return send_result(req, false, error);
    switch (core_of(req).connect(ssid, password, std::move(parameters))) {
        case ESP_OK:
            return send_result(req, true, "Connection initiated");
        case ESP_ERR_INVALID_ARG:
            return send_result(req,
                               false,
                               "The name can have up to 32 characters. A password needs 8 to 64.");
        default:
            return send_result(req, false, "Busy. Please try again.");
    }
}

esp_err_t post_reset(httpd_req_t* req) {
    const bool ok = core_of(req).forget_all() == ESP_OK;
    return send_result(req, ok, ok ? "Configuration reset" : "Busy. Please try again.");
}

bool on_setup_network(httpd_req_t* req) {
    esp_netif_ip_info_t ap;
    sockaddr_storage local = {};
    socklen_t size = sizeof(local);
    if (esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"), &ap) != ESP_OK ||
        getsockname(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr*>(&local), &size) != 0) {
        return false;
    }
#if CONFIG_LWIP_IPV6
    if (local.ss_family == AF_INET6) {
        const auto& v6 = reinterpret_cast<const sockaddr_in6&>(local).sin6_addr;
        return IN6_IS_ADDR_V4MAPPED(&v6) && v6.un.u32_addr[3] == ap.ip.addr;
    }
#endif
    return reinterpret_cast<const sockaddr_in&>(local).sin_addr.s_addr == ap.ip.addr;
}

esp_err_t send_not_found(httpd_req_t* req) {
    httpd_resp_set_status(req, HTTPD_404);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "Not found");
}

// Returning ESP_FAIL closes the connection. After ESP_OK the server would first read the rest of an
// unread body, however long, while every other request waits.
template <auto Handler, size_t MaxBody = 0>
esp_err_t portal_route(httpd_req_t* req) {
    const size_t body = body_length(req);
    if (!on_setup_network(req)) {
        const esp_err_t err = send_not_found(req);
        return body == 0 ? err : ESP_FAIL;
    }
    return body <= MaxBody ? Handler(req) : ESP_FAIL;
}

// Phones probe for internet access on many host names, which our DNS sends here.
esp_err_t handle_unknown_url(httpd_req_t* req, httpd_err_code_t) {
    const bool has_body = body_length(req) != 0;  // read now: a response discards the headers
    esp_err_t err;
    if (on_setup_network(req)) {
        esp_netif_ip_info_t ap;
        esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"), &ap);
        char location[32];
        snprintf(location, sizeof(location), "http://" IPSTR "/", IP2STR(&ap.ip));
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", location);
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        // iOS only detects a portal if the redirect has a body.
        err = httpd_resp_sendstr(req, "Redirecting to the setup page");
    } else {
        err = send_not_found(req);
    }
    return has_body ? ESP_FAIL : err;
}

struct Route {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
};

constexpr Route kRoutes[] = {
    {"/", HTTP_GET, portal_route<get_page>},
    {"/portal", HTTP_GET, portal_route<get_page>},
    {"/scan", HTTP_GET, portal_route<get_scan>},
    {"/status", HTTP_GET, portal_route<get_status>},
    {"/networks.json", HTTP_GET, portal_route<get_networks>},
    {"/connect", HTTP_POST, portal_route<post_connect, kMaxBody>},
    {"/reset", HTTP_POST, portal_route<post_reset>},
};

}  // namespace

void register_routes(Core& core) {
    const httpd_handle_t server = core.options().server;
    for (size_t i = 0; i < std::size(kRoutes); i++) {
        httpd_uri_t route = {};
        route.uri = kRoutes[i].uri;
        route.method = kRoutes[i].method;
        route.handler = kRoutes[i].handler;
        route.user_ctx = &core;
        const esp_err_t err = httpd_register_uri_handler(server, &route);
        if (err == ESP_OK) {
            core.registered_routes |= 1u << i;
        } else {
            ESP_LOGE(TAG, "route %s: %s", route.uri, esp_err_to_name(err));
        }
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, handle_unknown_url);
}

void unregister_routes(Core& core) {
    const httpd_handle_t server = core.options().server;
    for (size_t i = 0; i < std::size(kRoutes); i++) {
        // Leave a route alone if the app had it before us.
        if (core.registered_routes & (1u << i)) {
            httpd_unregister_uri_handler(server, kRoutes[i].uri, kRoutes[i].method);
        }
    }
    core.registered_routes = 0;
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, nullptr);
}

}  // namespace flexifi
