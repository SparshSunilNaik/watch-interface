#include "api_server.h"

#include <esp_http_server.h>
#include <esp_log.h>

#include <string>

namespace elma::esp {
namespace {

const char* TAG = "elma-api";

std::string header(httpd_req_t* req, const char* name, size_t max_len = 256) {
  size_t len = httpd_req_get_hdr_value_len(req, name);
  if (len == 0 || len > max_len) return {};
  std::string v(len + 1, '\0');
  if (httpd_req_get_hdr_value_str(req, name, &v[0], v.size()) != ESP_OK) return {};
  v.resize(len);
  return v;
}

const char* status_line(int status) {
  switch (status) {
    case 200: return "200 OK";
    case 201: return "201 Created";
    case 202: return "202 Accepted";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 409: return "409 Conflict";
    case 413: return "413 Payload Too Large";
    case 415: return "415 Unsupported Media Type";
    case 422: return "422 Unprocessable Entity";
    case 503: return "503 Service Unavailable";
    case 507: return "507 Insufficient Storage";
    default: return "500 Internal Server Error";
  }
}

esp_err_t send(httpd_req_t* req, const HttpResponse& r) {
  httpd_resp_set_status(req, status_line(r.status));
  httpd_resp_set_type(req, r.content_type);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, r.body.data(), static_cast<ssize_t>(r.body.size()));
}

}  // namespace

int ApiServer::handle(httpd_req* req) {
  ApiServer* self = static_cast<ApiServer*>(req->user_ctx);
  HttpRequest r;
  r.method = http_method_str(static_cast<enum http_method>(req->method));
  r.path = req->uri;
  size_t q = r.path.find('?');
  if (q != std::string::npos) r.path.resize(q);
  r.authorization = header(req, "Authorization");
  r.content_type = header(req, "Content-Type");

  if (req->content_len > self->max_body_) {
    HttpResponse too_big{413,
                         "{\"schema_version\":\"1.0\",\"error\":{\"code\":\"PAYLOAD_TOO_LARGE\","
                         "\"message\":\"Request body too large\"}}"};
    return send(req, too_big);
  }
  r.body.resize(req->content_len);
  size_t got = 0;
  while (got < req->content_len) {
    int n = httpd_req_recv(req, &r.body[got], req->content_len - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (n <= 0) return ESP_FAIL;  // connection dropped; httpd closes the socket
    got += static_cast<size_t>(n);
  }
  return send(req, self->router_.handle(r));
}

bool ApiServer::start(int port) {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = static_cast<uint16_t>(port);
  cfg.ctrl_port = static_cast<uint16_t>(port + 1);
  cfg.stack_size = 12288;  // ArduinoJson documents + router
  cfg.max_open_sockets = 5;
  cfg.lru_purge_enable = true;
  cfg.recv_wait_timeout = 5;
  cfg.send_wait_timeout = 5;
  cfg.uri_match_fn = httpd_uri_match_wildcard;
  cfg.max_uri_handlers = 6;
  httpd_handle_t h = nullptr;
  if (httpd_start(&h, &cfg) != ESP_OK) {
    ESP_LOGE(TAG, "httpd_start failed on port %d", port);
    return false;
  }
  for (httpd_method_t m : {HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE, HTTP_PATCH}) {
    httpd_uri_t u = {};
    u.uri = "/*";
    u.method = m;
    u.handler = &ApiServer::handle;
    u.user_ctx = this;
    httpd_register_uri_handler(h, &u);
  }
  server_ = h;
  ESP_LOGI(TAG, "watch API listening on port %d", port);
  return true;
}

void ApiServer::stop() {
  if (server_) httpd_stop(static_cast<httpd_handle_t>(server_));
  server_ = nullptr;
}

}  // namespace elma::esp
