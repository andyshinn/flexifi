// The parts of esp_http_server that portal_http.cpp uses, for page_test.cpp. A request has no
// headers and no body; the response is kept in the request.
#pragma once

#include <sys/types.h>

#include <map>
#include <string>

#include "fake_idf.hpp"

enum httpd_method_t { HTTP_GET, HTTP_POST };
enum httpd_err_code_t { HTTPD_404_NOT_FOUND };
#define HTTPD_404 "404 Not Found"

struct httpd_req_t {
    void* user_ctx = nullptr;
    std::string status = "200 OK";
    std::string type;
    std::map<std::string, std::string> headers;
    std::string body;
    const char* sent_from = nullptr;  // what httpd_resp_send() got
    bool finished = false;
};
struct httpd_uri_t {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
    void* user_ctx;
};
using httpd_err_handler_func_t = esp_err_t (*)(httpd_req_t*, httpd_err_code_t);

namespace fake {
inline std::map<std::string, httpd_uri_t> routes;
inline size_t max_resp_headers = 8;
}

inline esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t* route) {
    fake::routes[route->uri] = *route;
    return ESP_OK;
}
inline esp_err_t httpd_unregister_uri_handler(httpd_handle_t, const char* uri, httpd_method_t) {
    fake::routes.erase(uri);
    return ESP_OK;
}
inline esp_err_t
httpd_register_err_handler(httpd_handle_t, httpd_err_code_t, httpd_err_handler_func_t) {
    return ESP_OK;
}
inline esp_err_t httpd_resp_set_status(httpd_req_t* req, const char* status) {
    req->status = status;
    return ESP_OK;
}
inline esp_err_t httpd_resp_set_type(httpd_req_t* req, const char* type) {
    req->type = type;
    return ESP_OK;
}
inline esp_err_t httpd_resp_set_hdr(httpd_req_t* req, const char* name, const char* value) {
    if (req->headers.size() >= fake::max_resp_headers)
        return ESP_FAIL;
    req->headers[name] = value;
    return ESP_OK;
}
inline esp_err_t httpd_resp_send(httpd_req_t* req, const char* data, ssize_t size) {
    req->sent_from = data;
    req->body.assign(data, size);
    req->finished = true;
    return ESP_OK;
}
inline esp_err_t httpd_resp_sendstr(httpd_req_t* req, const char* text) {
    return httpd_resp_send(req, text, strlen(text));
}
inline esp_err_t httpd_resp_send_chunk(httpd_req_t* req, const char* data, ssize_t size) {
    if (size == 0)
        req->finished = true;
    else
        req->body.append(data, size);
    return ESP_OK;
}
inline size_t httpd_req_get_hdr_value_len(httpd_req_t*, const char*) {
    return 0;
}
inline esp_err_t httpd_req_get_hdr_value_str(httpd_req_t*, const char*, char*, size_t) {
    return ESP_ERR_NOT_FOUND;
}
inline int httpd_req_to_sockfd(httpd_req_t*) {
    return 0;
}
inline int httpd_req_recv(httpd_req_t*, char*, size_t) {
    return 0;
}
inline esp_netif_t* esp_netif_get_handle_from_ifkey(const char*) {
    return nullptr;
}
