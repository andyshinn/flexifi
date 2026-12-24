#include <cstdio>
#include <string>
#include <string_view>

#include "core.hpp"
#include "esp_log.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "text.hpp"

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

namespace flexifi {
namespace {

const char* TAG = "flexifi";
constexpr size_t kMaxBody = 512;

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
    return true;  // NETWORKS is filled in by the script; CUSTOM_PARAMETERS is not supported
}

// Streams the template from flash and fills in the {{PLACEHOLDERS}} on the way.
esp_err_t get_page(httpd_req_t* req) {
    const Theme theme = find_theme(core_of(req).options().theme);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");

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
    json += "\"}";
    return send_json(req, json);
}

esp_err_t get_networks(httpd_req_t* req) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    std::string part = "{\"networks\":[";
    for (const ScanNetwork& network : core_of(req).scan_results()) {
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

esp_err_t post_connect(httpd_req_t* req) {
    if (req->content_len > kMaxBody)
        return send_result(req, false, "Request too long");
    std::string body(req->content_len, '\0');
    for (size_t received = 0; received < body.size();) {
        const int n = httpd_req_recv(req, body.data() + received, body.size() - received);
        if (n <= 0)
            return ESP_FAIL;
        received += n;
    }

    std::string ssid, password;
    if (!form_field(body, "ssid", ssid) || !form_field(body, "password", password)) {
        return send_result(req, false, "Invalid request");
    }
    switch (core_of(req).connect(ssid, password)) {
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

// Phones probe for internet access on many host names, which our DNS sends here. Redirect to the
// address the request arrived at: the portal's own, or the station's for a client on that network.
esp_err_t redirect_to_page(httpd_req_t* req, httpd_err_code_t) {
    char location[32] = "/";
    sockaddr_storage local = {};
    socklen_t size = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr*>(&local), &size) == 0) {
        in_addr address = {};
#if CONFIG_LWIP_IPV6
        if (local.ss_family == AF_INET6) {
            const auto& v6 = reinterpret_cast<const sockaddr_in6&>(local).sin6_addr;
            if (IN6_IS_ADDR_V4MAPPED(&v6))
                address.s_addr = v6.un.u32_addr[3];
        }
#endif
        if (local.ss_family == AF_INET) {
            address = reinterpret_cast<const sockaddr_in&>(local).sin_addr;
        }
        if (address.s_addr != 0) {
            snprintf(location, sizeof(location), "http://%s/", inet_ntoa(address));
        }
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    // iOS only detects a portal if the redirect has a body.
    return httpd_resp_sendstr(req, "Redirecting to the setup page");
}

struct Route {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
};

constexpr Route kRoutes[] = {
    {"/", HTTP_GET, get_page},
    {"/portal", HTTP_GET, get_page},
    {"/scan", HTTP_GET, get_scan},
    {"/status", HTTP_GET, get_status},
    {"/networks.json", HTTP_GET, get_networks},
    {"/connect", HTTP_POST, post_connect},
    {"/reset", HTTP_POST, post_reset},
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
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, redirect_to_page);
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
